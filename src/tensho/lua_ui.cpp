// Tensho Edition: API Lua `tensho.ui` (ver lua_ui.h).
//
// O script Lua roda numa thread de trabalho (BackgroundScriptRunner); a janela é do thread da interface, então
// cada chamada vai por agi::dispatch::Main().Sync, como o ProgressSink::ShowDialog do Aegisub. Enquanto a thread
// do script espera, a thread da interface pode chamar de volta o Lua (on_preview) no mesmo estado: o script está
// parado dentro da própria chamada, então não há acesso concorrente.

#include "lua_ui.h"

#include "lua_ui_core.h"

#include "json_tree.h"
#include "preview_panel.h"
#include "sidebar_core.h"
#include "theme.h"

#include "dialogs.h"
#include "options.h"

#include <libaegisub/color.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>

#include <lua.hpp>

#include <wx/app.h>
#include <wx/dialog.h>
#include <wx/display.h>
#include <wx/stockitem.h>
#include <wx/thread.h>
#include <wx/timer.h>
#include <wx/utils.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <wrl.h>
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;

namespace tensho::luaui {

namespace {

#include "ui_kit_data.inc"

std::atomic<bool> g_from_panel{false};
/// Há uma janela de display aberta (ou à espera do próximo diálogo do mesmo script). Lida pela thread do script em EndSession.
std::atomic<bool> g_session_open{false};
/// O usuário fechou a janela enquanto o script preparava o próximo modo: o próximo display do mesmo script cancela em vez de reabrir.
std::atomic<bool> g_abandoned{false};

constexpr int kReadyTimerId = 9801;
constexpr int kReadyTimeoutMs = 12000;

std::wstring Widen(std::string const& s) {
	if (s.empty()) return {};
	int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
	std::wstring w(n, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
	return w;
}

std::string Narrow(std::wstring_view w) {
	if (w.empty()) return {};
	int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
	std::string s(n, '\0');
	WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
	return s;
}

std::string EnvVar(const char *name) {
	char buf[1024];
	DWORD n = GetEnvironmentVariableA(name, buf, sizeof(buf));
	return n > 0 && n < sizeof(buf) ? std::string(buf, n) : std::string();
}

/// Log dos testes de fumaça (TENSHO_PREVIEW_DIAG), o mesmo arquivo do painel Preview.
void Diag(std::string const& text) {
	std::string f = EnvVar("TENSHO_PREVIEW_DIAG");
	if (f.empty()) return;
	SYSTEMTIME st;
	GetLocalTime(&st);
	char ts[48];
	snprintf(ts, sizeof(ts), "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
	std::ofstream out(std::filesystem::path(Widen(f)), std::ios::app | std::ios::binary);
	out << ts << "ui: " << text << "\n";
}

void ReplaceFirst(std::string &s, std::string const& what, std::string const& with) {
	size_t p = s.find(what);
	if (p != std::string::npos) s.replace(p, what.size(), with);
}

std::string KitFile(const unsigned char *data, size_t n) { return std::string(reinterpret_cast<const char *>(data), n); }

/// Página do diálogo: index.html com o CSS e o JS embutidos (NavigateToString não tem como servir arquivos).
std::string KitHtml() {
	std::string html = KitFile(kUiKit_index_html, kUiKit_index_html_size);
	ReplaceFirst(html, "<link rel=\"stylesheet\" href=\"kit.css\">", "<style>\n" + KitFile(kUiKit_kit_css, kUiKit_kit_css_size) + "\n</style>");
	ReplaceFirst(html, "<script src=\"layouts.js\"></script>", "<script>\n" + KitFile(kUiKit_layouts_js, kUiKit_layouts_js_size) + "\n</script>");
	ReplaceFirst(html, "<script src=\"kit.js\"></script>", "<script>\n" + KitFile(kUiKit_kit_js, kUiKit_kit_js_size) + "\n</script>");
	return html;
}

struct Page {
	std::string html;
	std::string init_json;      ///< objeto JS atribuído a window.__tensho_init
	std::string extra_script;   ///< roda antes dos scripts da página (a ponte, no tensho.ui.open)
	std::string dialog_json;    ///< só o diálogo (tensho.ui.display): é o que vai para uma janela já aberta (modos como abas)
};

struct Outcome {
	bool failed = false;
	std::string reason;
	bool message = false;     ///< o usuário enviou algo (botão ou submit)
	std::string message_json;
};

/// Resposta de uma chamada de display à thread do script: a thread Lua espera aqui enquanto a janela (na thread da
/// interface) trabalha. Vale a primeira resposta.
struct Pending {
	std::mutex m;
	std::condition_variable cv;
	bool ready = false;
	Outcome oc;

	void Set(Outcome o) {
		std::lock_guard<std::mutex> l(m);
		if (ready) return;
		oc = std::move(o);
		ready = true;
		cv.notify_all();
	}
	bool Ready() {
		std::lock_guard<std::mutex> l(m);
		return ready;
	}
	Outcome Wait() {
		std::unique_lock<std::mutex> l(m);
		cv.wait(l, [&] { return ready; });
		return oc;
	}
};

COREWEBVIEW2_COLOR WebColor() {
	wxColour w = theme::Ui().window;
	return COREWEBVIEW2_COLOR{255, w.Red(), w.Green(), w.Blue()};
}

/// Janela modal com um WebView2 ocupando tudo.
class UiWindow final : public wxDialog {
public:
	enum class End { Closed, Message, Failed };

	End end = End::Closed;
	std::string final_message;
	std::function<std::string(std::string const&)> on_preview;
	std::string fail_reason;
	std::shared_ptr<Pending> pending;   ///< a chamada de display à espera (tensho.ui.display); nulo em tensho.ui.open

	UiWindow(wxWindow *parent, wxWindow *center_on, std::string const& title, Page page)
	: wxDialog(parent, wxID_ANY, wxString::FromUTF8(title), wxDefaultPosition, wxDefaultSize,
	           wxDEFAULT_DIALOG_STYLE | wxCLIP_CHILDREN)
	, center_on(center_on)
	, page(std::move(page))
	, ready_timer(this, kReadyTimerId)
	{
		SetBackgroundColour(theme::Ui().window);
		SetClientSize(FromDIP(wxSize(480, 260)));
		Bind(wxEVT_SIZE, [this](wxSizeEvent &e) { UpdateBounds(); e.Skip(); });
		Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent &e) {
			if (awaiting) { g_abandoned = true; Diag("janela fechada entre dois modos"); }   // o script não reabre a janela
			e.Skip();
		});
		Bind(wxEVT_ACTIVATE, [this](wxActivateEvent &e) { if (e.GetActive()) FocusWeb(); e.Skip(); });
		Bind(wxEVT_TIMER, [this](wxTimerEvent &) { Fail("a janela não respondeu a tempo"); }, kReadyTimerId);
		theme_listener = theme::AddListener([this] {
			SetBackgroundColour(theme::Ui().window);
			ApplyBackground();
			Post("{\"type\":\"theme\",\"ui\":" + theme::UiJson() + "}");
			Refresh();
		});
		ready_timer.Start(kReadyTimeoutMs, wxTIMER_ONE_SHOT);
		CenterOnMain();
		StartWeb();
	}

	/// A janela está aberta, esperando o script mandar o próximo diálogo (um modo trocado por aba)?
	bool CanReuse() const { return awaiting && !done && controller && view; }

	/// Troca o conteúdo da janela aberta pelo diálogo seguinte do mesmo script: sem fechar, sem piscar, na mesma posição.
	void Reload(std::string const& title, Page const& next, std::shared_ptr<Pending> pend) {
		pending = std::move(pend);
		awaiting = false;
		end = End::Closed;
		final_message.clear();
		if (GetTitle() != wxString::FromUTF8(title)) SetTitle(wxString::FromUTF8(title));
		Post("{\"type\":\"dialog\",\"dialog\":" + next.dialog_json + "}");
		FocusWeb();
		Diag("reload: mesma janela");
	}

	/// Fim do script (ou do uso da janela): fecha e responde "cancelado" a quem ainda espera.
	void CloseSession() {
		if (done) return;
		done = true;
		end = End::Closed;
		if (pending) { Outcome oc; pending->Set(oc); }
		Finish();
	}

	~UiWindow() override {
		*alive = false;
		ready_timer.Stop();
		theme::RemoveListener(theme_listener);
		if (controller) controller->Close();
	}

private:
	wxWindow *center_on;
	Page page;
	wxTimer ready_timer;
	int theme_listener = 0;
	bool sized = false;
	bool awaiting = false;   ///< enviou uma troca de modo (keep) e espera o próximo diálogo do script
	std::shared_ptr<bool> alive = std::make_shared<bool>(true);
	ComPtr<ICoreWebView2Environment> env;
	ComPtr<ICoreWebView2Controller> controller;
	ComPtr<ICoreWebView2> view;

	bool done = false;

	void Fail(std::string const& why) {
		if (done) return;
		done = true;
		end = End::Failed;
		fail_reason = why;
		Diag("falhou: " + why);
		CallAfter([this] { if (IsModal()) EndModal(wxID_CANCEL); });
	}

	void Finish() {
		CallAfter([this] { if (IsModal()) EndModal(wxID_OK); });
	}

	void UpdateBounds() {
		if (!controller) return;
		wxSize sz = GetClientSize();
		RECT r{0, 0, std::max(sz.x, 1), std::max(sz.y, 1)};
		controller->put_Bounds(r);
		controller->NotifyParentWindowPositionChanged();
	}

	void ApplyBackground() {
		ComPtr<ICoreWebView2Controller2> c2;
		if (controller && SUCCEEDED(controller.As(&c2))) c2->put_DefaultBackgroundColor(WebColor());
	}

	void FocusWeb() {
		if (controller) controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
	}

	/// Centraliza na janela principal (ou na tela, se ela estiver minimizada), sempre dentro da área útil.
	void CenterOnMain() {
		wxSize s = GetSize();
		wxRect r;
		if (center_on && center_on->IsShownOnScreen()) r = center_on->GetScreenRect();
		else r = wxDisplay(0u).GetClientArea();
		int di = wxDisplay::GetFromPoint(wxPoint(r.x + r.width / 2, r.y + r.height / 2));
		wxRect work = wxDisplay(di == wxNOT_FOUND ? 0 : di).GetClientArea();
		int x = std::clamp(r.x + (r.width - s.x) / 2, work.x, std::max(work.x, work.GetRight() - s.x));
		int y = std::clamp(r.y + (r.height - s.y) / 2, work.y, std::max(work.y, work.GetBottom() - s.y));
		Move(x, y);
	}

	/// Depois de mudar de tamanho, mantém o canto de cima à esquerda e só puxa a janela de volta se passar da área útil.
	void KeepOnScreen() {
		wxRect r = GetRect();
		int di = wxDisplay::GetFromWindow(this);
		wxRect work = wxDisplay(di == wxNOT_FOUND ? 0 : di).GetClientArea();
		int x = std::clamp(r.x, work.x, std::max(work.x, work.GetRight() - r.width));
		int y = std::clamp(r.y, work.y, std::max(work.y, work.GetBottom() - r.height));
		if (x != r.x || y != r.y) Move(x, y);
	}

	void Post(std::string const& json) {
		if (view) view->PostWebMessageAsJson(Widen(json).c_str());
	}

	/// O JS informa o tamanho do conteúdo em px CSS; a janela ajusta (limitada pela tela) e centraliza na principal.
	void ApplySize(double w, double h) {
		if (w < 1 || h < 1) return;
		wxSize decor = GetSize() - GetClientSize();
		int di = wxDisplay::GetFromWindow(center_on ? center_on : this);
		wxRect work = wxDisplay(di == wxNOT_FOUND ? 0 : di).GetClientArea();
		int maxw = std::max(FromDIP(320), work.width - decor.x - FromDIP(24));
		int maxh = std::max(FromDIP(160), work.height - decor.y - FromDIP(24));
		int cw = std::clamp(FromDIP(static_cast<int>(w)), FromDIP(260), maxw);
		int ch = std::clamp(FromDIP(static_cast<int>(h)), FromDIP(90), maxh);
		SetClientSize(cw, ch);
		if (!sized) {
			sized = true;
			ready_timer.Stop();
			FocusWeb();
			CenterOnMain();
		}
		else KeepOnScreen();   // troca de modo: a janela fica onde está (só garante que não saia da tela)
		UpdateBounds();
		Diag("size css=" + std::to_string(static_cast<int>(w)) + "x" + std::to_string(static_cast<int>(h)) +
		     " client=" + std::to_string(cw) + "x" + std::to_string(ch));
	}

	void PickColor(json::Node const& n) {
		int id = static_cast<int>(n.Num("id"));
		bool alpha = n.Flag("alpha");
		agi::Color col;
		if (!detail::ParseHexColor(n.Str("value"), col)) col = agi::Color();
		auto reply = [this, id, alpha](agi::Color c) {
			Post("{\"type\":\"color\",\"id\":" + std::to_string(id) + ",\"value\":" + json::quote(c.GetHexFormatted(alpha)) + "}");
		};
		GetColorFromUser(this, col, alpha, reply);
		FocusWeb();
	}

	void OnMessage(std::string const& msg) {
		json::Node n;
		if (!json::parse(msg, n) || n.kind != json::Node::Object) return;
		std::string type = n.Str("type");
		if (type == "size") ApplySize(n.Num("w"), n.Num("h"));
		else if (type == "submit" || type == "cancel") {
			if (done || awaiting) return;
			if (type == "submit" && n.Flag("keep")) {
				// troca de modo (aba): responde ao script, mas a janela fica aberta para o diálogo seguinte
				awaiting = true;
				Diag("troca de modo: botao " + std::to_string(static_cast<int>(n.Num("button", -1))));
				end = End::Message;
				final_message = msg;
				if (pending) { Outcome oc; oc.message = true; oc.message_json = msg; pending->Set(std::move(oc)); }
				return;
			}
			done = true;
			end = type == "submit" ? End::Message : End::Closed;
			final_message = msg;
			Finish();
		}
		else if (type == "pick_color") PickColor(n);
		else if (type == "preview") {
			int id = static_cast<int>(n.Num("id"));
			json::Node const *d = n.Get("data");
			std::string res = "null";
			if (on_preview) res = on_preview(d ? json::to_string(*d) : "null");
			Post("{\"type\":\"preview_result\",\"id\":" + std::to_string(id) + ",\"data\":" + (res.empty() ? "null" : res) + "}");
		}
	}

	void StartWeb() {
		auto flag = alive;
		auto options = Make<CoreWebView2EnvironmentOptions>();
		std::wstring args = WebViewBrowserArgs();
		options->put_AdditionalBrowserArguments(args.c_str());
		std::wstring data = WebViewUserDataFolder();
		std::error_code ec;
		std::filesystem::create_directories(data, ec);

		HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, data.c_str(), options.Get(),
			Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
				[this, flag](HRESULT result, ICoreWebView2Environment *e) -> HRESULT {
					if (!*flag) return S_OK;
					if (FAILED(result) || !e) { Fail("WebView2 indisponível"); return S_OK; }
					env = e;
					env->CreateCoreWebView2Controller(reinterpret_cast<HWND>(GetHWND()),
						Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
							[this, flag](HRESULT r2, ICoreWebView2Controller *c) -> HRESULT {
								if (!*flag) return S_OK;
								if (FAILED(r2) || !c) { Fail("não foi possível criar o controle WebView2"); return S_OK; }
								controller = c;
								OnController();
								return S_OK;
							}).Get());
					return S_OK;
				}).Get());
		if (FAILED(hr)) Fail("WebView2 indisponível");
	}

	void OnController() {
		auto flag = alive;
		controller->get_CoreWebView2(&view);
		controller->put_IsVisible(TRUE);
		ApplyBackground();
		UpdateBounds();

		ComPtr<ICoreWebView2Settings> st;
		if (SUCCEEDED(view->get_Settings(&st))) {
			st->put_AreDefaultContextMenusEnabled(FALSE);
			st->put_IsStatusBarEnabled(FALSE);
			st->put_IsZoomControlEnabled(FALSE);
			st->put_AreDevToolsEnabled(EnvVar("TENSHO_PREVIEW_DEBUG_PORT").empty() ? FALSE : TRUE);
			ComPtr<ICoreWebView2Settings3> st3;
			if (SUCCEEDED(st.As(&st3))) st3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
		}

		EventRegistrationToken tok;
		// a página é nossa: nada de sair para a internet ou para arquivos
		view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
			[](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *a) -> HRESULT {
				LPWSTR uri = nullptr;
				a->get_Uri(&uri);
				std::string u = uri ? Narrow(uri) : std::string();
				if (uri) CoTaskMemFree(uri);
				if (u.rfind("http", 0) == 0 || u.rfind("file", 0) == 0) a->put_Cancel(TRUE);
				return S_OK;
			}).Get(), &tok);
		view->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
			[](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *a) -> HRESULT { a->put_Handled(TRUE); return S_OK; }).Get(), &tok);
		view->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
			[this, flag](ICoreWebView2 *, ICoreWebView2WebMessageReceivedEventArgs *a) -> HRESULT {
				if (!*flag) return S_OK;
				LPWSTR json = nullptr;
				if (SUCCEEDED(a->get_WebMessageAsJson(&json)) && json) {
					std::string msg = Narrow(json);
					CoTaskMemFree(json);
					OnMessage(msg);
				}
				return S_OK;
			}).Get(), &tok);
		view->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
			[this, flag](ICoreWebView2 *, ICoreWebView2NavigationCompletedEventArgs *) -> HRESULT {
				if (*flag) FocusWeb();
				return S_OK;
			}).Get(), &tok);
		view->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>(
			[this, flag](ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *) -> HRESULT {
				if (*flag) Fail("o processo do WebView2 caiu");
				return S_OK;
			}).Get(), &tok);
		controller->add_MoveFocusRequested(Callback<ICoreWebView2MoveFocusRequestedEventHandler>(
			[](ICoreWebView2Controller *, ICoreWebView2MoveFocusRequestedEventArgs *a) -> HRESULT { a->put_Handled(TRUE); return S_OK; }).Get(), &tok);

		std::string script = "window.__tensho_init = " + page.init_json + ";\n" + page.extra_script;
		HRESULT hr = view->AddScriptToExecuteOnDocumentCreated(Widen(script).c_str(),
			Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
				[this, flag](HRESULT r, LPCWSTR) -> HRESULT {
					if (!*flag) return S_OK;
					if (FAILED(r)) { Fail("falha ao preparar a página"); return S_OK; }
					view->NavigateToString(Widen(page.html).c_str());
					return S_OK;
				}).Get());
		if (FAILED(hr)) Fail("falha ao preparar a página");
	}
};

// ---------------------------------------------------------------------------------------------------------------
// Lua <-> C++

[[noreturn]] void Bad(std::string const& m) { throw std::runtime_error(m); }

std::string FieldStr(lua_State *L, int t, const char *name, std::string def = {}) {
	lua_getfield(L, t, name);
	if (lua_isstring(L, -1)) def = lua_tostring(L, -1);
	lua_pop(L, 1);
	return def;
}

double FieldNum(lua_State *L, int t, const char *name, double def, bool *present = nullptr) {
	lua_getfield(L, t, name);
	bool is = lua_isnumber(L, -1) != 0;
	if (is) def = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (present) *present = is;
	return def;
}

int FieldInt(lua_State *L, int t, const char *name, int def, bool *present = nullptr) {
	lua_getfield(L, t, name);
	bool is = lua_isnumber(L, -1) != 0;
	if (is) def = static_cast<int>(lua_tointeger(L, -1));
	lua_pop(L, 1);
	if (present) *present = is;
	return def;
}

bool FieldBool(lua_State *L, int t, const char *name, bool def) {
	lua_getfield(L, t, name);
	if (lua_isboolean(L, -1)) def = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return def;
}

std::string ButtonId(std::string const& s) {
	static const char *ids[] = {"ok", "yes", "save", "apply", "close", "no", "cancel", "help", "context_help"};
	for (const char *i : ids) if (s == i) return s;
	return {};
}

/// Lê a tabela do diálogo (argumentos 1..3 de aegisub.dialog.display) com as mesmas regras e erros do Automation 4.
Model ReadModel(lua_State *L) {
	Model m;
	if (!lua_istable(L, 1)) Bad("Cannot create config dialog from something non-table");

	for (int i = 1;; ++i) {
		lua_rawgeti(L, 1, i);
		if (lua_isnil(L, -1)) { lua_pop(L, 1); break; }
		if (!lua_istable(L, -1)) Bad("bad control table entry");
		int t = lua_gettop(L);
		Control c;
		c.cls = FieldStr(L, t, "class");
		std::transform(c.cls.begin(), c.cls.end(), c.cls.begin(), [](unsigned char ch) { return static_cast<char>(tolower(ch)); });
		if (!KnownClass(c.cls)) Bad("bad control table entry");
		c.name = FieldStr(L, t, "name");
		c.hint = FieldStr(L, t, "hint");
		c.x = FieldInt(L, t, "x", 0);
		c.y = FieldInt(L, t, "y", 0);
		c.w = FieldInt(L, t, "width", 1);
		c.h = FieldInt(L, t, "height", 1);
		c.label = FieldStr(L, t, "label");
		bool has_min = false, has_max = false;
		if (c.cls == "intedit") {
			c.value = FieldInt(L, t, "value", 0);
			c.min = FieldInt(L, t, "min", INT_MIN, &has_min);
			c.max = FieldInt(L, t, "max", INT_MAX, &has_max);
		}
		else if (c.cls == "floatedit") {
			c.value = FieldNum(L, t, "value", 0.0);
			c.min = FieldNum(L, t, "min", -DBL_MAX, &has_min);
			c.max = FieldNum(L, t, "max", DBL_MAX, &has_max);
			c.step = FieldNum(L, t, "step", 0.0);
		}
		else if (c.cls == "checkbox") c.flag = FieldBool(L, t, "value", false);
		else if (c.cls == "edit" || c.cls == "textbox" || c.cls == "alpha") {
			c.text = FieldStr(L, t, "value");
			c.text = FieldStr(L, t, "text", c.text);   // comportamento não documentado do Aegisub: `text` também vale
		}
		else if (c.cls == "dropdown") {
			c.text = FieldStr(L, t, "value");
			lua_getfield(L, t, "items");
			if (lua_istable(L, -1)) {
				int it = lua_gettop(L);
				lua_pushnil(L);
				while (lua_next(L, it)) {
					if (lua_isstring(L, -1)) c.items.push_back(lua_tostring(L, -1));
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
		else if (c.IsColor()) c.text = FieldStr(L, t, "value");
		ApplyDefaults(c, has_min, has_max);
		m.controls.push_back(std::move(c));
		lua_pop(L, 1);
	}

	if (lua_istable(L, 2)) {
		for (int i = 1;; ++i) {
			lua_rawgeti(L, 2, i);
			if (lua_isnil(L, -1)) { lua_pop(L, 1); break; }
			if (!lua_isstring(L, -1)) Bad("bad button entry");
			m.buttons.push_back({lua_tostring(L, -1), "", ""});
			lua_pop(L, 1);
		}
	}
	if (lua_istable(L, 3)) {
		lua_pushnil(L);
		while (lua_next(L, 3)) {
			if (!lua_isstring(L, -2) || !lua_isstring(L, -1)) Bad("bad button id entry");
			std::string key = lua_tostring(L, -2), label = lua_tostring(L, -1);
			auto btn = std::find_if(m.buttons.begin(), m.buttons.end(), [&](Button const& b) { return b.label == label; });
			if (btn == m.buttons.end()) Bad("Invalid button for id " + key);
			btn->id = ButtonId(key);
			lua_pop(L, 1);
		}
	}
	return m;
}

void PushResult(lua_State *L, Model const& m, Result const& r) {
	if (r.cancelled || r.button < 0) lua_pushboolean(L, 0);
	else lua_pushstring(L, m.buttons[r.button].label.c_str());
	lua_createtable(L, 0, static_cast<int>(m.controls.size()));
	for (size_t i = 0; i < m.controls.size(); ++i) {
		Out const& o = r.values[i];
		switch (o.kind) {
			case Out::Nil: lua_pushnil(L); break;
			case Out::String: lua_pushlstring(L, o.str.data(), o.str.size()); break;
			case Out::Integer: lua_pushinteger(L, static_cast<lua_Integer>(o.num)); break;
			case Out::Number: lua_pushnumber(L, o.num); break;
			case Out::Bool: lua_pushboolean(L, o.b ? 1 : 0); break;
		}
		lua_setfield(L, -2, m.controls[i].name.c_str());
	}
}

/// Lua -> JSON. Tabelas com chaves 1..n viram lista; as outras, objeto (chaves numéricas viram texto).
void LuaToJson(lua_State *L, int idx, std::string &out, int depth) {
	if (idx < 0 && idx > LUA_REGISTRYINDEX) idx = lua_gettop(L) + idx + 1;
	if (depth > 32) { out += "null"; return; }
	switch (lua_type(L, idx)) {
		case LUA_TBOOLEAN: out += lua_toboolean(L, idx) ? "true" : "false"; break;
		case LUA_TNUMBER: out += json::number(lua_tonumber(L, idx)); break;
		case LUA_TSTRING: {
			size_t n;
			const char *s = lua_tolstring(L, idx, &n);
			out += json::quote(std::string_view(s, n));
			break;
		}
		case LUA_TTABLE: {
			size_t len = lua_objlen(L, idx);
			size_t count = 0;
			lua_pushnil(L);
			while (lua_next(L, idx)) { ++count; lua_pop(L, 1); }
			if (len > 0 && count == len) {
				out += '[';
				for (size_t i = 1; i <= len; ++i) {
					if (i > 1) out += ',';
					lua_rawgeti(L, idx, static_cast<int>(i));
					LuaToJson(L, -1, out, depth + 1);
					lua_pop(L, 1);
				}
				out += ']';
			}
			else {
				out += '{';
				bool first = true;
				lua_pushnil(L);
				while (lua_next(L, idx)) {
					int kt = lua_type(L, -2);
					if (kt == LUA_TSTRING || kt == LUA_TNUMBER) {
						if (!first) out += ',';
						first = false;
						// lua_tostring muda o tipo da chave em lugar; copia antes
						lua_pushvalue(L, -2);
						size_t n;
						const char *k = lua_tolstring(L, -1, &n);
						out += json::quote(std::string_view(k, n));
						lua_pop(L, 1);
						out += ':';
						LuaToJson(L, -1, out, depth + 1);
					}
					lua_pop(L, 1);
				}
				out += '}';
			}
			break;
		}
		default: out += "null"; break;
	}
}

void JsonToLua(lua_State *L, json::Node const& n) {
	switch (n.kind) {
		case json::Node::Null: lua_pushnil(L); break;
		case json::Node::Bool: lua_pushboolean(L, n.b ? 1 : 0); break;
		case json::Node::Number: lua_pushnumber(L, n.num); break;
		case json::Node::String: lua_pushlstring(L, n.str.data(), n.str.size()); break;
		case json::Node::Array:
			lua_createtable(L, static_cast<int>(n.items.size()), 0);
			for (size_t i = 0; i < n.items.size(); ++i) {
				JsonToLua(L, n.items[i]);
				lua_rawseti(L, -2, static_cast<int>(i + 1));
			}
			break;
		case json::Node::Object:
			lua_createtable(L, 0, static_cast<int>(n.members.size()));
			for (auto const& m : n.members) {
				JsonToLua(L, m.second);
				lua_setfield(L, -2, m.first.c_str());
			}
			break;
	}
}

wxWindow *DialogParent() {
	wxWindow *w = wxGetActiveWindow();
	return w ? w : wxTheApp->GetTopWindow();
}

template<class F>
void OnMain(F &&fn) {
	if (wxIsMainThread()) fn();
	else agi::dispatch::Main().Sync(std::forward<F>(fn));
}

Outcome RunWindow(std::string const& title, std::function<Page()> make_page, std::function<std::string(std::string const&)> on_preview) {
	Outcome oc;
	OnMain([&] {
		try {
			UiWindow w(DialogParent(), wxTheApp->GetTopWindow(), title, make_page());
			w.on_preview = std::move(on_preview);
			w.ShowModal();
			oc.failed = w.end == UiWindow::End::Failed;
			oc.reason = w.fail_reason;
			oc.message = w.end == UiWindow::End::Message;
			oc.message_json = w.final_message;
		}
		catch (std::exception const& e) {
			oc.failed = true;
			oc.reason = e.what();
		}
	});
	return oc;
}

/// Janela de display aberta para o script atual (só a thread da interface mexe). Várias chamadas seguidas de
/// tensho.ui.display do mesmo script usam esta mesma janela quando a anterior foi uma troca de modo (aba).
///
/// Decisão (etapa 2.8): um único loop modal. A 1ª chamada abre a janela e fica no ShowModal, dentro de um job da
/// fila principal; a thread do script espera numa Pending (não bloqueia a interface). Uma troca de modo responde à
/// Pending sem fechar a janela; a chamada seguinte, outro job no mesmo loop, só manda o novo diálogo (mensagem
/// "dialog") para o JS, que troca o conteúdo. Nada de esconder e reexibir (piscaria e perderia a posição).
/// A janela fecha no clique de qualquer botão que não seja troca de modo, ou no fim do script (EndSession).
UiWindow *g_session = nullptr;

Outcome FailedOutcome(std::string const& why) {
	Outcome oc;
	oc.failed = true;
	oc.reason = why;
	return oc;
}

/// Roda na thread da interface. `make_page` monta a página (usa wx) e `pend` é a resposta que a thread do script espera.
void DisplayJob(std::shared_ptr<Pending> pend, std::string title, std::function<Page()> make_page) {
	if (g_abandoned.load()) { Diag("display: janela fechada pelo usuario, cancela"); pend->Set(Outcome()); return; }   // o usuário fechou a janela entre dois modos: cancela
	Page page;
	try { page = make_page(); }
	catch (std::exception const& e) { pend->Set(FailedOutcome(e.what())); return; }

	if (g_session && g_session->CanReuse()) {
		g_session->Reload(title, page, pend);
		return;
	}
	try {
		UiWindow w(DialogParent(), wxTheApp->GetTopWindow(), title, std::move(page));
		w.pending = pend;
		g_session = &w;
		g_session_open = true;
		w.ShowModal();
		g_session = nullptr;
		g_session_open = false;
		Diag(std::string("janela encerrada: ") + (w.end == UiWindow::End::Message ? "botao" : w.end == UiWindow::End::Failed ? "falha" : "fechada"));
		Outcome oc;
		oc.failed = w.end == UiWindow::End::Failed;
		oc.reason = w.fail_reason;
		oc.message = w.end == UiWindow::End::Message;
		oc.message_json = w.final_message;
		w.pending->Set(std::move(oc));   // a resposta da chamada atual (a que a thread do script ainda espera, se houver)
	}
	catch (std::exception const& e) {
		g_session = nullptr;
		g_session_open = false;
		pend->Set(FailedOutcome(e.what()));
	}
}

/// Quando a janela nova não abre: usa o diálogo comum do Aegisub com os mesmos argumentos.
int FallbackDisplay(lua_State *L) {
	int n = std::min(lua_gettop(L), 3);
	lua_getglobal(L, "aegisub");
	lua_getfield(L, -1, "dialog");
	lua_getfield(L, -1, "display");
	if (!lua_isfunction(L, -1)) Bad("aegisub.dialog.display indisponivel");
	lua_remove(L, -2);
	lua_remove(L, -2);
	int base = lua_gettop(L) - 1;
	for (int i = 1; i <= n; ++i) lua_pushvalue(L, i);
	lua_call(L, n, LUA_MULTRET);
	return lua_gettop(L) - base;
}

std::string ThemeJson() { return theme::UiJson(); }

/// Idioma dos rótulos dos layouts ("pt" ou "en"): o mesmo `lang` do tensho_global.conf que o loader usa.
std::string KitLang() {
	try {
		std::ifstream in(std::filesystem::path(config::path->Decode("?user/tensho_global.conf").wstring()), std::ios::binary);
		std::ostringstream ss;
		ss << in.rdbuf();
		return sidebar::ConfLang(ss.str());
	}
	catch (std::exception const&) { return "en"; }
}

int Display(lua_State *L) {
	Model m = ReadModel(L);   // erros viram erro de Lua em Guarded

	// 4º argumento: o título (texto) ou { title =, layout = } (layout = id do layout da ferramenta em ui-kit/layouts)
	std::string title, layout;
	if (lua_isstring(L, 4)) title = lua_tostring(L, 4);
	else if (lua_istable(L, 4)) {
		title = FieldStr(L, 4, "title");
		layout = FieldStr(L, 4, "layout");
	}

	auto make_page = [&]() -> Page {
		if (m.buttons.empty()) {
			m.buttons.push_back({"", "ok", wxStripMenuCodes(wxGetStockLabel(wxID_OK, wxSTOCK_WITHOUT_ELLIPSIS)).utf8_string()});
			m.buttons.push_back({"", "cancel", wxStripMenuCodes(wxGetStockLabel(wxID_CANCEL, wxSTOCK_WITHOUT_ELLIPSIS)).utf8_string()});
		}
		Page page;
		page.html = KitHtml();
		page.dialog_json = ToJson(m, title, layout);
		page.init_json = "{\"theme\":" + ThemeJson() + ",\"lang\":" + json::quote(KitLang()) + ",\"dialog\":" + page.dialog_json + "}";
		Diag("display: " + std::to_string(m.controls.size()) + " controles, " + std::to_string(m.buttons.size()) + " botoes");
		return page;
	};

	Outcome oc;
	if (wxIsMainThread()) oc = RunWindow(title, make_page, nullptr);   // sem thread de script: janela própria, como antes
	else {
		// thread do script: o job roda na fila principal (o loop modal fica lá) e esta thread espera a resposta.
		// `m` e `make_page` vivem até a resposta chegar, porque esta thread só volta depois dela.
		auto pend = std::make_shared<Pending>();
		agi::dispatch::Main().Async([pend, title, make_page] { DisplayJob(pend, title, make_page); });
		oc = pend->Wait();
	}

	if (oc.failed) return FallbackDisplay(L);

	Result r;
	json::Node msg;
	if (oc.message && json::parse(oc.message_json, msg)) r = ReadResult(m, msg);
	else r = CancelledResult(m);
	PushResult(L, m, r);
	return 2;
}

int Open(lua_State *L) {
	if (!lua_istable(L, 1)) Bad("tensho.ui.open espera uma tabela");
	std::string html = FieldStr(L, 1, "html");
	std::string title = FieldStr(L, 1, "title");
	if (html.empty()) Bad("tensho.ui.open: html vazio");
	int width = FieldInt(L, 1, "width", 0);
	int height = FieldInt(L, 1, "height", 0);

	std::string data = "null";
	lua_getfield(L, 1, "data");
	if (!lua_isnil(L, -1)) { data.clear(); LuaToJson(L, -1, data, 0); }
	lua_pop(L, 1);

	int ref = LUA_NOREF;
	lua_getfield(L, 1, "on_preview");
	if (lua_isfunction(L, -1)) ref = luaL_ref(L, LUA_REGISTRYINDEX);
	else lua_pop(L, 1);

	std::function<std::string(std::string const&)> preview;
	if (ref != LUA_NOREF) {
		preview = [L, ref](std::string const& json_in) -> std::string {
			int top = lua_gettop(L);
			std::string out = "null";
			lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
			json::Node n;
			if (json::parse(json_in, n)) JsonToLua(L, n); else lua_pushnil(L);
			if (lua_pcall(L, 1, 1, 0) == 0) { out.clear(); LuaToJson(L, -1, out, 0); }
			else LOG_E("tensho/ui") << "on_preview falhou: " << (lua_isstring(L, -1) ? lua_tostring(L, -1) : "?");
			lua_settop(L, top);
			return out;
		};
	}

	Outcome oc = RunWindow(title, [&]() -> Page {
		Page page;
		page.html = html;
		page.init_json = "{\"theme\":" + ThemeJson() + ",\"data\":" + data + (width > 0 ? ",\"width\":" + std::to_string(width) : "") +
		                 (height > 0 ? ",\"height\":" + std::to_string(height) : "") + "}";
		page.extra_script = KitFile(kUiKit_kit_js, kUiKit_kit_js_size);
		return page;
	}, std::move(preview));
	if (ref != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, ref);

	if (oc.failed) {
		lua_pushnil(L);
		lua_pushstring(L, "failed");
		return 2;
	}
	json::Node msg;
	if (oc.message && json::parse(oc.message_json, msg) && msg.Str("type") == "submit") {
		if (json::Node const *d = msg.Get("data")) { JsonToLua(L, *d); return 1; }
	}
	lua_pushnil(L);
	return 1;
}

int LaunchedFrom(lua_State *L) {
	lua_pushstring(L, g_from_panel.load() ? "panel" : "other");
	return 1;
}

/// Erros de C++ viram erros de Lua sem atravessar a pilha do Lua com exceções.
template<int (*fn)(lua_State *)>
int Guarded(lua_State *L) {
	std::string err;
	int n = 0;
	try { n = fn(L); }
	catch (std::exception const& e) { err = e.what(); }
	if (!err.empty()) return luaL_error(L, "%s", err.c_str());
	return n;
}

}

void EndSession() {
	g_abandoned = false;
	if (!g_session_open.load()) return;
	Diag("fim do script: fecha a janela que ficou aberta");
	agi::dispatch::Main().Sync([] {
		if (g_session) g_session->CloseSession();
	});
}

void SetLaunchedFromPanel(bool panel) { g_from_panel.store(panel); }
bool LaunchedFromPanel() { return g_from_panel.load(); }

void Register(lua_State *L) {
	lua_createtable(L, 0, 1);   // tensho
	lua_createtable(L, 0, 3);   // tensho.ui
	lua_pushcfunction(L, Guarded<Display>);
	lua_setfield(L, -2, "display");
	lua_pushcfunction(L, Guarded<Open>);
	lua_setfield(L, -2, "open");
	lua_pushcfunction(L, LaunchedFrom);
	lua_setfield(L, -2, "launched_from");
	lua_setfield(L, -2, "ui");
	lua_setglobal(L, "tensho");
}

}
