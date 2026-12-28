// Tensho Edition: API Lua `tensho.ui` (ver lua_ui.h).
//
// O script Lua roda numa thread de trabalho (BackgroundScriptRunner); a janela é do thread da interface, então
// cada chamada vai por agi::dispatch::Main().Sync, como o ProgressSink::ShowDialog do Aegisub. Enquanto a thread
// do script espera, a thread da interface pode chamar de volta o Lua (on_preview) no mesmo estado: o script está
// parado dentro da própria chamada, então não há acesso concorrente.

#include "lua_ui.h"

#include "lua_ui_core.h"

#include "json_tree.h"
#include "preview_box.h"
#include "preview_panel.h"
#include "sidebar_core.h"
#include "theme.h"

#include "dialogs.h"
#include "options.h"

#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../ass_info.h"
#include "../ass_style.h"
#include "../async_video_provider.h"
#include "../auto4_lua.h"
#include "../include/aegisub/context.h"
#include "../include/aegisub/subtitles_provider.h"
#include "../project.h"
#include "../selection_controller.h"
#include "../video_controller.h"
#include "../video_frame.h"

#include <libaegisub/background_runner.h>

#include <libaegisub/color.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>

#include <lua.hpp>

#include <wx/app.h>
#include <wx/base64.h>
#include <wx/dialog.h>
#include <wx/display.h>
#include <wx/image.h>
#include <wx/mstream.h>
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
#include <chrono>
#include <deque>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <regex>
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
/// Contexto da macro em execução (vídeo e arquivo reais). Ligado por SetContext; só leitura.
std::atomic<agi::Context *> g_context{nullptr};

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
	std::deque<std::string> jobs;   ///< pedidos da janela para a thread do script (prévia, quadro do vídeo): só o mais novo vale

	/// A janela pede um trabalho à thread do script, que está parada em Display.
	void Push(std::string job) {
		std::lock_guard<std::mutex> l(m);
		if (ready) return;
		jobs.push_back(std::move(job));
		cv.notify_all();
	}
	bool HasJobs() {
		std::lock_guard<std::mutex> l(m);
		return !jobs.empty();
	}
	/// Espera a resposta final (false) ou um pedido (true, em `job`: descarta os mais antigos). Resposta final tem prioridade.
	bool WaitOrJob(std::string &job) {
		std::unique_lock<std::mutex> l(m);
		cv.wait(l, [&] { return ready || !jobs.empty(); });
		if (ready) return false;
		job = std::move(jobs.back());
		jobs.clear();
		return true;
	}
	Outcome Get() {
		std::lock_guard<std::mutex> l(m);
		return oc;
	}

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

// ---- memória do kit (2.11): estado que o kit lembra entre aberturas (ex.: o interruptor ReverseK do Karaoke FX) ----
// Arquivo ?user/tensho_ui_memory.json, só chaves e textos. No Aegisub portátil de teste fica na pasta do portátil.
std::filesystem::path MemoPath() { return std::filesystem::path(config::path->Decode("?user/tensho_ui_memory.json").wstring()); }

std::vector<std::pair<std::string, std::string>> MemoRead() {
	std::vector<std::pair<std::string, std::string>> out;
	try {
		std::ifstream in(MemoPath(), std::ios::binary);
		std::ostringstream ss;
		ss << in.rdbuf();
		json::Node n;
		if (json::parse(ss.str(), n) && n.kind == json::Node::Object)
			for (auto const& m : n.members) if (m.second.kind == json::Node::String) out.emplace_back(m.first, m.second.str);
	}
	catch (std::exception const&) { out.clear(); }
	return out;
}

std::string MemoToJson(std::vector<std::pair<std::string, std::string>> const& v) {
	std::string o = "{";
	for (size_t i = 0; i < v.size(); ++i) {
		if (i) o += ',';
		o += json::quote(v[i].first) + ":" + json::quote(v[i].second);
	}
	return o + "}";
}

std::string MemoJson() { return MemoToJson(MemoRead()); }

void MemoSet(std::string const& key, std::string const& value) {
	if (key.empty() || key.size() > 120 || value.size() > 2000) return;
	try {
		auto v = MemoRead();
		bool found = false;
		for (auto &p : v) if (p.first == key) { p.second = value; found = true; }
		if (!found && v.size() < 200) v.emplace_back(key, value);
		std::ofstream out(MemoPath(), std::ios::binary | std::ios::trunc);
		out << MemoToJson(v);
	}
	catch (std::exception const&) {}
}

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

	/// Chamado na thread da interface (via Main().Async): manda uma mensagem ao JS.
	void PostJson(std::string const& json) { Post(json); }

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
		// fora do evento do WebView2: com o seletor aberto (modal) dentro dele, a página não conseguiria responder
		// e a prévia não acompanharia a cor
		CallAfter([this, flag = alive, col, alpha, reply] {
			if (!*flag || done) return;
			GetColorFromUser(this, col, alpha, reply);
			if (*flag) FocusWeb();
		});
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
		else if (type == "memo_set") MemoSet(n.Str("key"), n.Str("value"));
		else if (type == "render" || type == "frame" || type == "zoom") {
			// pedidos da prévia: quem responde é a thread do script, parada dentro de Display
			if (pending && !awaiting && !done) pending->Push(msg);
		}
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

/// A tabela de valores (segundo retorno de aegisub.dialog.display).
void PushValues(lua_State *L, Model const& m, Result const& r) {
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

void PushResult(lua_State *L, Model const& m, Result const& r) {
	if (r.cancelled || r.button < 0) lua_pushboolean(L, 0);
	else lua_pushstring(L, m.buttons[r.button].label.c_str());
	PushValues(L, m, r);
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

/// tensho.ui.sandbox(subs, sel [, max]) -> sandbox, holder, sel2
/// Cria um arquivo temporário (cabeçalho, estilos e só as primeiras `max` linhas selecionadas, padrão 1) e o devolve
/// embrulhado como o `subs` de uma macro. `holder` é o dono do arquivo (some quando coletado); `sel2` é a seleção nele.
/// O arquivo real não é tocado. Ver ui-kit/preview.lua.
struct SandboxHolder {
	std::unique_ptr<AssFile> file;
};

/// Assinatura de uma linha (tudo o que a distingue): a prévia "só o que é novo" compara as linhas depois da ferramenta com estas.
std::string LineSig(AssDialogue const& e) {
	std::string const& st = e.Style;
	std::string const& ac = e.Actor;
	std::string const& ef = e.Effect;
	std::string const& tx = e.Text;
	return std::to_string(static_cast<int>(e.Start)) + "|" + std::to_string(static_cast<int>(e.End)) + "|" + std::to_string(e.Layer) + "|" +
	       std::to_string(e.Margin[0]) + "," + std::to_string(e.Margin[1]) + "," + std::to_string(e.Margin[2]) + "|" + (e.Comment ? "1" : "0") + "|" +
	       st + "|" + ac + "|" + ef + "|" + tx;
}

/// Linhas originais da última caixa de areia criada (thread do script, a mesma que roda a prévia).
std::vector<std::string> g_sandbox_sigs;
const char *kHolderMeta = "tensho.ui.sandbox";

int Sandbox(lua_State *L) {
	if (!lua_isuserdata(L, 1) || !lua_istable(L, 2)) Bad("tensho.ui.sandbox espera (subs, sel)");
	int max = static_cast<int>(luaL_optinteger(L, 3, 1));
	Automation4::LuaAssFile *src = Automation4::LuaAssFile::GetObjPointer(L, 1, false);
	AssFile *real = src->GetAssFile();

	size_t offset = real->Info.size() + real->Styles.size();
	std::vector<size_t> picked;   // índices (0-based) em Events
	for (int i = 1;; ++i) {
		lua_rawgeti(L, 2, i);
		if (lua_isnil(L, -1)) { lua_pop(L, 1); break; }
		if (lua_isnumber(L, -1)) {
			long long idx = lua_tointeger(L, -1) - 1 - static_cast<long long>(offset);
			if (idx >= 0 && idx < static_cast<long long>(real->Events.size())) picked.push_back(static_cast<size_t>(idx));
		}
		lua_pop(L, 1);
	}
	std::sort(picked.begin(), picked.end());
	picked.erase(std::unique(picked.begin(), picked.end()), picked.end());
	if (static_cast<int>(picked.size()) > std::max(1, max)) picked.resize(std::max(1, max));
	if (picked.empty()) Bad("tensho.ui.sandbox: nenhuma linha selecionada");
	g_sandbox_sigs.clear();

	auto file = std::make_unique<AssFile>();
	file->Info = real->Info;
	file->Styles.clone_from(real->Styles,
		[](AssStyle const& e) { return new AssStyle(e); },
		[](AssStyle *e) { delete e; });
	size_t k = 0, pi = 0;
	for (auto const& ev : real->Events) {
		if (pi < picked.size() && picked[pi] == k) {
			file->Events.push_back(*new AssDialogue(ev));
			g_sandbox_sigs.push_back(LineSig(ev));
			++pi;
		}
		++k;
	}

	AssFile *raw = file.get();
	new Automation4::LuaAssFile(L, raw, true, false);   // deixa o userdata na pilha (sandbox)
	// holder
	auto *h = static_cast<SandboxHolder **>(lua_newuserdata(L, sizeof(SandboxHolder *)));
	*h = new SandboxHolder{std::move(file)};
	if (luaL_newmetatable(L, kHolderMeta)) {
		lua_pushcfunction(L, [](lua_State *LL) -> int {
			auto **hh = static_cast<SandboxHolder **>(lua_touserdata(LL, 1));
			if (hh && *hh) { delete *hh; *hh = nullptr; }
			return 0;
		});
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);

	lua_createtable(L, static_cast<int>(picked.size()), 0);
	for (size_t i = 0; i < picked.size(); ++i) {
		lua_pushinteger(L, static_cast<lua_Integer>(offset + 1 + i));   // offset + 1 = primeira linha de evento
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	return 3;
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
Outcome FailedOutcome(std::string const& why) {
	Outcome oc;
	oc.failed = true;
	oc.reason = why;
	return oc;
}

// ---------------------------------------------------------------------------------------------------------------
// Prévia em loop das ferramentas (etapa 2.9)
//
// Tudo roda na thread do script, que está parada dentro de Display esperando a janela: a janela empurra pedidos
// ("render", "frame") na fila da Pending e Display os atende aqui, no mesmo estado Lua, sem concorrência.
//  - render: chama a função de prévia que a ferramenta passou (preview.lua: make_preview), que roda a GUI da ferramenta
//    contra um arquivo de areia (tensho.ui.sandbox); depois o arquivo resultante é desenhado pelo libass em até 60
//    quadros, cobrindo o início ao fim da linha, e os quadros vão ao JS como JPEG em base64.
//  - frame: o quadro atual do vídeo, para o Color Tracker.

/// Sem interface: o provedor de legendas só usa o runner para mostrar "Atualizando índice de fontes".
class SilentSink final : public agi::ProgressSink {
public:
	void SetIndeterminate() override {}
	void SetTitle(std::string const&) override {}
	void SetMessage(std::string const&) override {}
	void SetProgress(int64_t, int64_t) override {}
	void Log(std::string const&) override {}
	bool IsCancelled() override { return false; }
};

class SilentRunner final : public agi::BackgroundRunner {
public:
	void Run(std::function<void(agi::ProgressSink *)> task) override {
		SilentSink sink;
		task(&sink);
	}
};

/// Provedor de legendas próprio da prévia (não mexe no do vídeo). Criado na primeira prévia e mantido até o fim do processo.
SubtitlesProvider *PreviewProvider() {
	static SilentRunner runner;
	static SubtitlesProvider *provider = nullptr;
	if (!provider) provider = SubtitlesProviderFactory::GetProvider(&runner).release();
	return provider;
}

constexpr int kPreviewWidth = 560;
constexpr int kPreviewMaxH = 220;       ///< altura máxima da área da prévia do texto
constexpr int kPreviewMargin = 24;      ///< margem em volta do texto, em pixels do PlayRes
constexpr int kPreviewMaxFrames = 60;
constexpr int kPreviewFps = 15;
constexpr int kPreviewMaxMs = 8000;
constexpr int kPreviewLuaMs = 4000;     ///< tempo máximo da ferramenta rodando na caixa de areia
constexpr int kPreviewTotalMs = 9000;   ///< tempo máximo de uma prévia inteira

std::string EncodeImage(wxImage &img) {
	static bool jpeg = wxImage::FindHandler(wxBITMAP_TYPE_JPEG) != nullptr;
	wxMemoryOutputStream os;
	bool ok;
	if (jpeg) {
		img.SetOption(wxIMAGE_OPTION_QUALITY, 82);
		ok = img.SaveFile(os, wxBITMAP_TYPE_JPEG);
	}
	else ok = img.SaveFile(os, wxBITMAP_TYPE_PNG);
	if (!ok) return {};
	std::vector<unsigned char> buf(os.GetSize());
	os.CopyTo(buf.data(), buf.size());
	return (jpeg ? "data:image/jpeg;base64," : "data:image/png;base64,") + wxBase64Encode(buf.data(), buf.size()).utf8_string();
}

/// Quadro do vídeo atual (ou o do tempo `ms`, se >= 0) reduzido para w x h em BGRA. Vazio se não há vídeo.
std::vector<unsigned char> VideoBackground(int w, int h, int ms) {
	std::vector<unsigned char> out;
	agi::Context *c = g_context.load();
	if (!c || !c->project || !c->project->VideoProvider() || !c->videoController) return out;
	try {
		int fn = ms >= 0 ? c->videoController->FrameAtTime(ms) : c->videoController->GetFrameN();
		fn = std::clamp(fn, 0, std::max(0, c->project->VideoProvider()->GetFrameCount() - 1));
		auto fr = c->project->VideoProvider()->GetFrame(fn, c->videoController->TimeAtFrame(fn) / 1000.0, true);
		if (!fr || fr->width <= 0 || fr->height <= 0) return out;
		wxImage img = GetImage(*fr);
		if (!img.IsOk()) return out;
		img.Rescale(w, h, wxIMAGE_QUALITY_BILINEAR);
		out.resize(static_cast<size_t>(w) * h * 4);
		const unsigned char *rgb = img.GetData();
		for (int i = 0; i < w * h; ++i) {
			out[i * 4 + 0] = rgb[i * 3 + 2];
			out[i * 4 + 1] = rgb[i * 3 + 1];
			out[i * 4 + 2] = rgb[i * 3 + 0];
			out[i * 4 + 3] = 255;
		}
	}
	catch (std::exception const&) { out.clear(); }
	return out;
}

struct RenderedFrames {
	std::vector<std::string> frames;
	int w = 0, h = 0, start_ms = 0, dur_ms = 0;
	bool empty = false;   ///< nenhum pixel visível em nenhum quadro
	std::string error;
};

/// PNG com alfa (a prévia só do texto: o xadrez escuro vem do CSS, atrás da imagem).
std::string EncodePng(wxImage &img) {
	wxMemoryOutputStream os;
	if (!img.SaveFile(os, wxBITMAP_TYPE_PNG)) return {};
	std::vector<unsigned char> buf(os.GetSize());
	os.CopyTo(buf.data(), buf.size());
	return "data:image/png;base64," + wxBase64Encode(buf.data(), buf.size()).utf8_string();
}

/// O libass só mistura sobre o fundo (sem canal alfa): desenha o mesmo quadro sobre preto e sobre branco. Cb = a*c e
/// Cw = a*c + (1-a)*255, logo a = 1 - (Cw-Cb)/255 e c = Cb/a. Devolve o alfa (0..255) de cada pixel.
void AlphaFromBlackWhite(std::vector<unsigned char> const& blk, std::vector<unsigned char> const& wht, size_t npx, std::vector<unsigned char> &alpha) {
	alpha.resize(npx);
	for (size_t i = 0; i < npx; ++i) {
		int d = (wht[i * 4] - blk[i * 4]) + (wht[i * 4 + 1] - blk[i * 4 + 1]) + (wht[i * 4 + 2] - blk[i * 4 + 2]);
		alpha[i] = static_cast<unsigned char>(std::clamp(255 - (d + 1) / 3, 0, 255));
	}
}

/// 2.11: texto no canto do quadro (ex.: \pos(0,0) do Counter) sai cortado pelo próprio quadro. Para a prévia, o script de areia
/// (descartável) ganha uma margem de `m` px em volta: o PlayRes cresce 2m e as posições (\pos, \move, \org e \clip retangular) andam m.
std::string ShiftNumber(std::string const& s, double m) {
	char b[48];
	snprintf(b, sizeof(b), "%.3f", atof(s.c_str()) + m);
	std::string o = b;
	while (!o.empty() && o.back() == '0') o.pop_back();
	if (!o.empty() && o.back() == '.') o.pop_back();
	return o;
}

template<class F>
std::string ReplaceEach(std::string const& s, std::regex const& re, F fn) {
	std::string out;
	auto last = s.cbegin();
	for (std::sregex_iterator it(s.begin(), s.end(), re), end; it != end; ++it) {
		out.append(last, (*it)[0].first);
		out += fn(*it);
		last = (*it)[0].second;
	}
	out.append(last, s.cend());
	return out;
}

std::string ShiftTagArgs(std::string const& text, double m) {
	static const std::regex re_pos(R"(\\(pos|org)\(\s*(-?[0-9.]+)\s*,\s*(-?[0-9.]+)\s*\))");
	static const std::regex re_move(R"(\\move\(\s*(-?[0-9.]+)\s*,\s*(-?[0-9.]+)\s*,\s*(-?[0-9.]+)\s*,\s*(-?[0-9.]+)\s*((?:,[^)]*)?)\))");
	static const std::regex re_clip(R"(\\(i?clip)\(\s*(-?[0-9.]+)\s*,\s*(-?[0-9.]+)\s*,\s*(-?[0-9.]+)\s*,\s*(-?[0-9.]+)\s*\))");
	std::string t = ReplaceEach(text, re_pos, [&](std::smatch const& x) {
		return "\\" + x[1].str() + "(" + ShiftNumber(x[2], m) + "," + ShiftNumber(x[3], m) + ")";
	});
	t = ReplaceEach(t, re_move, [&](std::smatch const& x) {
		return "\\move(" + ShiftNumber(x[1], m) + "," + ShiftNumber(x[2], m) + "," + ShiftNumber(x[3], m) + "," + ShiftNumber(x[4], m) + x[5].str() + ")";
	});
	t = ReplaceEach(t, re_clip, [&](std::smatch const& x) {
		return "\\" + x[1].str() + "(" + ShiftNumber(x[2], m) + "," + ShiftNumber(x[3], m) + "," + ShiftNumber(x[4], m) + "," + ShiftNumber(x[5], m) + ")";
	});
	return t;
}

void ExpandScript(AssFile *ass, int m, int px, int py) {
	ass->SetScriptInfo("PlayResX", std::to_string(px + 2 * m));
	ass->SetScriptInfo("PlayResY", std::to_string(py + 2 * m));
	for (auto &e : ass->Events) {
		std::string t = e.Text;
		std::string shifted = ShiftTagArgs(t, m);
		if (shifted != t) e.Text = shifted;
	}
}

/// Desenha o arquivo de areia (já com o efeito) em quadros só com o texto, em PNG com alfa. `stop` interrompe entre os quadros.
/// Passo 1: desenha em baixa resolução e acha a união das caixas dos pixels visíveis de todos os quadros. Passo 2: desenha na
/// escala que faz essa caixa (mais a margem) caber na área da prévia e recorta todos os quadros por ela.
RenderedFrames RenderSandbox(AssFile *ass, std::function<bool()> const& stop, bool skip_comments = false) {
	RenderedFrames out;
	int t0 = INT_MAX, t1 = 0;
	bool any = false;
	for (auto const& e : ass->Events) {
		any = true;
		if (skip_comments && e.Comment) continue;
		t0 = std::min(t0, static_cast<int>(e.Start));
		t1 = std::max(t1, static_cast<int>(e.End));
	}
	if (!any) { out.error = "no-lines"; return out; }
	if (t0 == INT_MAX) { out.empty = true; return out; }   // só linhas escondidas (comentários): nada para mostrar
	int span = std::clamp(t1 - t0, 500, kPreviewMaxMs);
	int n = std::clamp(static_cast<int>(std::lround(span / 1000.0 * kPreviewFps)), 2, kPreviewMaxFrames);

	int px = 0, py = 0;
	ass->GetResolution(px, py);
	if (px <= 0 || py <= 0) { px = 1920; py = 1080; }

	SubtitlesProvider *prov = PreviewProvider();
	prov->LoadSubtitles(ass);
	out.start_ms = t0; out.dur_ms = span;
	auto time_of = [&](int i) { return (t0 + (static_cast<double>(span) * (i + 0.5)) / n) / 1000.0; };

	// desenha um quadro sobre preto e sobre branco, no tamanho w x h
	auto draw_pair = [&](int w, int h, double t, std::vector<unsigned char> &blk, std::vector<unsigned char> &wht) {
		size_t bytes = static_cast<size_t>(w) * h * 4;
		blk.assign(bytes, 0);
		wht.assign(bytes, 255);
		for (size_t i = 3; i < bytes; i += 4) blk[i] = 255;
		VideoFrame fb{std::move(blk), w, h, w * 4, false};
		VideoFrame fw{std::move(wht), w, h, w * 4, false};
		prov->DrawSubtitles(fb, t);
		prov->DrawSubtitles(fw, t);
		blk = std::move(fb.data);
		wht = std::move(fw.data);
	};

	// passo 1: caixa de todos os quadros
	double f1 = 480.0 / px;
	int w1 = 480, h1 = std::max(16, static_cast<int>(std::lround(py * f1)));
	previewbox::Box all;
	std::vector<unsigned char> blk, wht, alpha;
	auto scan = [&]() -> bool {
		all = previewbox::Box();
		for (int i = 0; i < n; ++i) {
			if (stop()) { out.error = "aborted"; return false; }
			draw_pair(w1, h1, time_of(i), blk, wht);
			AlphaFromBlackWhite(blk, wht, static_cast<size_t>(w1) * h1, alpha);
			all = previewbox::Union(all, previewbox::OfAlpha(alpha.data(), w1, h1, w1, 8));
		}
		return true;
	};
	if (!scan()) return out;
	if (all.Empty()) { out.empty = true; return out; }
	// 2.11: o texto encosta na borda do quadro (cortado): refaz com uma margem em volta (o PlayRes cresce, as posições andam)
	if (all.x0 <= 0 || all.y0 <= 0 || all.x1 >= w1 - 1 || all.y1 >= h1 - 1) {
		const int m = std::max(160, std::min(px, py) / 2);
		ExpandScript(ass, m, px, py);
		px += 2 * m; py += 2 * m;
		prov->LoadSubtitles(ass);
		f1 = 480.0 / px;
		h1 = std::max(16, static_cast<int>(std::lround(py * f1)));
		if (!scan()) return out;
		if (all.Empty()) { out.empty = true; return out; }
	}
	previewbox::Box pr = previewbox::Pad(previewbox::Rescale(all, 1.0 / f1, px, py), kPreviewMargin, px, py);

	// passo 2: escala para caber na área e recorte
	previewbox::Fit fit = previewbox::FitInto(pr.W(), pr.H(), kPreviewWidth, kPreviewMaxH, std::min(2.0, 3000.0 / px));
	const int cw = std::max(1, static_cast<int>(std::lround(px * fit.scale))), ch = std::max(1, static_cast<int>(std::lround(py * fit.scale)));
	previewbox::Box crop = previewbox::Rescale(pr, fit.scale, cw, ch);
	const int ow = crop.W(), oh = crop.H();
	out.w = ow; out.h = oh;
	for (int i = 0; i < n; ++i) {
		if (stop()) { out.error = "aborted"; out.frames.clear(); return out; }
		draw_pair(cw, ch, time_of(i), blk, wht);
		wxImage img(ow, oh, false);
		img.InitAlpha();
		unsigned char *rgb = img.GetData(), *al = img.GetAlpha();
		for (int y = 0; y < oh; ++y) {
			size_t row = (static_cast<size_t>(crop.y0 + y) * cw + crop.x0) * 4;
			for (int x = 0; x < ow; ++x) {
				size_t k = row + static_cast<size_t>(x) * 4;
				int d = (wht[k] - blk[k]) + (wht[k + 1] - blk[k + 1]) + (wht[k + 2] - blk[k + 2]);
				int a = std::clamp(255 - (d + 1) / 3, 0, 255);
				size_t o = static_cast<size_t>(y) * ow + x;
				al[o] = static_cast<unsigned char>(a);
				if (a == 0) { rgb[o * 3] = rgb[o * 3 + 1] = rgb[o * 3 + 2] = 0; continue; }
				rgb[o * 3 + 0] = static_cast<unsigned char>(std::min(255, blk[k + 2] * 255 / a));
				rgb[o * 3 + 1] = static_cast<unsigned char>(std::min(255, blk[k + 1] * 255 / a));
				rgb[o * 3 + 2] = static_cast<unsigned char>(std::min(255, blk[k + 0] * 255 / a));
			}
		}
		std::string enc = EncodePng(img);
		if (enc.empty()) { out.error = "encode"; out.frames.clear(); return out; }
		out.frames.push_back(std::move(enc));
	}
	return out;
}

UiWindow *g_session = nullptr;

/// Manda uma mensagem ao JS da janela de display, de qualquer thread.
void PostToWindow(std::string json) {
	agi::dispatch::Main().Async([json = std::move(json)] {
		if (g_session) g_session->PostJson(json);
	});
}

/// Hook de contagem do Lua: interrompe a ferramenta da prévia se passar do tempo ou se a janela já quer outra coisa.
struct PreviewGuard {
	std::chrono::steady_clock::time_point deadline;
	std::function<bool()> stop;
};
PreviewGuard *g_guard = nullptr;

void PreviewHook(lua_State *L, lua_Debug *) {
	if (g_guard && (std::chrono::steady_clock::now() > g_guard->deadline || g_guard->stop()))
		luaL_error(L, "TENSHO_PREVIEW_ABORT");
}

/// Cores dos estilos do arquivo real: {"Nome":{"c1":"#RRGGBB",...}}. Vazio se não há contexto.
std::string StylesJsonMembers() {
	agi::Context *c = g_context.load();
	if (!c || !c->ass) return {};
	std::string o = "\"styles\":{";
	bool first = true;
	for (auto const& st : c->ass->Styles) {
		if (!first) o += ',';
		first = false;
		o += json::quote(st.name) + ":{\"c1\":" + json::quote(st.primary.GetHexFormatted(false)) +
		     ",\"c2\":" + json::quote(st.secondary.GetHexFormatted(false)) +
		     ",\"c3\":" + json::quote(st.outline.GetHexFormatted(false)) +
		     ",\"c4\":" + json::quote(st.shadow.GetHexFormatted(false)) + "}";
	}
	return o + "}";
}

/// 2.11: a seleção tem alguma linha com tag de karaokê? (a Onda do Rainbow não funciona com \\k: o kit mostra um aviso)
std::string KaraokeJsonMember() {
	bool has = false;
	agi::Context *c = g_context.load();
	if (c && c->selectionController) {
		for (AssDialogue *d : c->selectionController->GetSelectedSet()) {
			std::string const& t = d->Text;
			if (HasKaraokeTag(t)) { has = true; break; }
		}
	}
	return std::string("\"karaoke\":") + (has ? "true" : "false");
}

/// Atende um pedido da janela (thread do script). Nunca lança: erro vira resposta {ok:false}.
void RunPreviewJob(lua_State *L, Model const& m, int preview_ref, std::shared_ptr<Pending> const& pend, std::string const& msg) {
	json::Node n;
	if (!json::parse(msg, n)) return;
	std::string type = n.Str("type");
	int id = static_cast<int>(n.Num("id"));
	auto fail = [&](std::string const& result_type, std::string const& why) {
		PostToWindow("{\"type\":" + json::quote(result_type) + ",\"id\":" + std::to_string(id) + ",\"ok\":false,\"error\":" + json::quote(why) + "}");
	};

	if (type == "frame") {
		try {
			agi::Context *c = g_context.load();
			int w = 480, px = 0, py = 0;
			if (!c || !c->ass) { fail("frame_result", "no-video"); return; }
			c->ass->GetResolution(px, py);
			if (px <= 0 || py <= 0) { px = 1920; py = 1080; }
			int h = std::max(16, static_cast<int>(std::lround(static_cast<double>(w) * py / px)));
			std::vector<unsigned char> bg = VideoBackground(w, h, -1);
			if (bg.empty()) { fail("frame_result", "no-video"); return; }
			VideoFrame f{bg, w, h, w * 4, false};
			wxImage img = GetImage(f);
			std::string enc = EncodeImage(img);
			if (enc.empty()) { fail("frame_result", "encode"); return; }
			PostToWindow("{\"type\":\"frame_result\",\"id\":" + std::to_string(id) + ",\"ok\":true,\"w\":" + std::to_string(w) + ",\"h\":" + std::to_string(h) +
			             ",\"px\":" + std::to_string(px) + ",\"py\":" + std::to_string(py) + ",\"img\":" + json::quote(enc) + "}");
		}
		catch (std::exception const& e) { fail("frame_result", e.what()); }
		return;
	}

	if (type == "zoom") {
		// lupa do Color Tracker: a região em volta do pixel (x, y em coordenadas do script) do quadro atual, em resolução cheia
		try {
			agi::Context *c = g_context.load();
			if (!c || !c->ass || !c->project || !c->project->VideoProvider() || !c->videoController) { fail("zoom_result", "no-video"); return; }
			int px = 0, py = 0;
			c->ass->GetResolution(px, py);
			if (px <= 0 || py <= 0) { px = 1920; py = 1080; }
			int half = std::clamp(static_cast<int>(n.Num("r", 5)), 1, 15);
			int fn = c->videoController->GetFrameN();
			fn = std::clamp(fn, 0, std::max(0, c->project->VideoProvider()->GetFrameCount() - 1));
			auto fr = c->project->VideoProvider()->GetFrame(fn, c->videoController->TimeAtFrame(fn) / 1000.0, true);
			if (!fr || fr->width <= 0 || fr->height <= 0) { fail("zoom_result", "no-video"); return; }
			wxImage img = GetImage(*fr);
			if (!img.IsOk()) { fail("zoom_result", "no-video"); return; }
			const int vw = img.GetWidth(), vh = img.GetHeight();
			const int cx = std::clamp(static_cast<int>(std::lround(n.Num("x") * vw / px)), 0, vw - 1);
			const int cy = std::clamp(static_cast<int>(std::lround(n.Num("y") * vh / py)), 0, vh - 1);
			const unsigned char *rgb = img.GetData();
			auto hex_at = [&](int x, int y) {
				if (x < 0 || y < 0 || x >= vw || y >= vh) return std::string();
				char b[8];
				const unsigned char *p = rgb + (static_cast<size_t>(y) * vw + x) * 3;
				snprintf(b, sizeof(b), "#%02X%02X%02X", p[0], p[1], p[2]);
				return std::string(b);
			};
			std::string o = "{\"type\":\"zoom_result\",\"id\":" + std::to_string(id) + ",\"ok\":true,\"n\":" + std::to_string(2 * half + 1) +
			                ",\"vx\":" + std::to_string(cx) + ",\"vy\":" + std::to_string(cy) + ",\"vw\":" + std::to_string(vw) + ",\"vh\":" + std::to_string(vh) +
			                ",\"hex\":" + json::quote(hex_at(cx, cy)) + ",\"px\":[";
			bool first_px = true;
			for (int dy = -half; dy <= half; ++dy)
				for (int dx = -half; dx <= half; ++dx) {
					if (!first_px) o += ',';
					first_px = false;
					o += json::quote(hex_at(cx + dx, cy + dy));
				}
			o += "]}";
			PostToWindow(std::move(o));
		}
		catch (std::exception const& e) { fail("zoom_result", e.what()); }
		return;
	}

	// render
	if (preview_ref == LUA_NOREF) { fail("render_result", "unavailable"); return; }
	auto t_begin = std::chrono::steady_clock::now();
	auto stop = [&] { return pend->Ready() || pend->HasJobs(); };

	Result r = ReadResult(m, n);
	int b = static_cast<int>(n.Num("button", -1));
	std::string label = (b >= 0 && b < static_cast<int>(m.buttons.size())) ? m.buttons[b].label : std::string();

	int top = lua_gettop(L);
	lua_rawgeti(L, LUA_REGISTRYINDEX, preview_ref);
	PushValues(L, m, r);
	lua_pushstring(L, label.c_str());

	PreviewGuard guard{t_begin + std::chrono::milliseconds(kPreviewLuaMs), stop};
	g_guard = &guard;
	lua_sethook(L, PreviewHook, LUA_MASKCOUNT, 20000);
	int rc = lua_pcall(L, 2, 2, 0);
	lua_sethook(L, nullptr, 0, 0);
	g_guard = nullptr;

	auto cleanup = [&] { lua_settop(L, top); };
	if (rc != 0) {
		std::string why = lua_isstring(L, -1) ? lua_tostring(L, -1) : "error";
		cleanup();
		if (why.find("TENSHO_PREVIEW_ABORT") != std::string::npos && stop()) return;   // há algo mais novo: não responde
		Diag("previa: erro: " + why);
		fail("render_result", why);
		return;
	}
	// resultados: top+1 = arquivo de areia (ou nil), top+2 = holder (ou texto do erro)
	if (!lua_isuserdata(L, top + 1)) {
		std::string why = lua_isstring(L, top + 2) ? lua_tostring(L, top + 2) : "error";
		cleanup();
		if (why.find("TENSHO_PREVIEW_ABORT") != std::string::npos && stop()) return;
		Diag("previa: sem arquivo: " + why);
		fail("render_result", why);
		return;
	}
	if (stop()) { cleanup(); return; }

	Automation4::LuaAssFile *laf = Automation4::LuaAssFile::GetObjPointer(L, top + 1, false);
	AssFile *ass = laf->GetAssFile();
	laf->ProcessingComplete();   // aplica no arquivo de areia as alterações que a ferramenta fez
	// 2.11 (layout `"loop": {"only_new": true}`): só o que a ferramenta criou ou alterou. As linhas originais, intactas, ficam
	// escondidas (viram comentário na caixa de areia, que é descartável): o Counter mostra só o contador, sem a linha atrás.
	const bool only_new = n.Flag("only_new");
	if (only_new) {
		std::vector<AssDialogue *> evs;
		std::vector<std::string> after;
		for (auto &e : ass->Events) { evs.push_back(&e); after.push_back(LineSig(e)); }
		std::vector<bool> fresh = NewOrChanged(g_sandbox_sigs, after);
		for (size_t i = 0; i < evs.size(); ++i) if (!fresh[i]) evs[i]->Comment = true;
	}
	auto t_lua = std::chrono::steady_clock::now();

	RenderedFrames rf;
	try { rf = RenderSandbox(ass, [&] { return stop() || std::chrono::steady_clock::now() > t_begin + std::chrono::milliseconds(kPreviewTotalMs); }, only_new); }
	catch (std::exception const& e) { rf.error = e.what(); }
	cleanup();   // o holder só é coletado depois que o arquivo de areia não é mais usado
	if (!rf.error.empty()) {
		if (rf.error == "aborted" && stop()) return;
		Diag("previa: falhou: " + rf.error);
		fail("render_result", rf.error);
		return;
	}
	auto t_end = std::chrono::steady_clock::now();
	if (rf.empty) {
		Diag("previa: sem texto visivel");
		PostToWindow("{\"type\":\"render_result\",\"id\":" + std::to_string(id) + ",\"ok\":true,\"empty\":true,\"frames\":[]}");
		return;
	}
	auto ms = [](auto a, auto b2) { return static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(b2 - a).count()); };
	Diag("previa: " + std::to_string(rf.frames.size()) + " quadros " + std::to_string(rf.w) + "x" + std::to_string(rf.h) + " lua=" +
	     std::to_string(ms(t_begin, t_lua)) + "ms render=" + std::to_string(ms(t_lua, t_end)) + "ms");
	std::string o = "{\"type\":\"render_result\",\"id\":" + std::to_string(id) + ",\"ok\":true,\"w\":" + std::to_string(rf.w) + ",\"h\":" + std::to_string(rf.h) +
	                ",\"start\":" + std::to_string(rf.start_ms) + ",\"ms\":" + std::to_string(rf.dur_ms) + ",\"took\":" + std::to_string(ms(t_begin, t_end)) + ",\"frames\":[";
	for (size_t i = 0; i < rf.frames.size(); ++i) {
		if (i) o += ',';
		o += json::quote(rf.frames[i]);
	}
	o += "]}";
	PostToWindow(std::move(o));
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

	// 4º argumento: o título (texto) ou { title =, layout =, preview = function } (layout = id do layout da ferramenta em
	// ui-kit/layouts; preview = função de tensho.ui.make_preview, que liga a prévia em loop da janela)
	std::string title, layout, back;
	int preview_ref = LUA_NOREF;
	if (lua_isstring(L, 4)) title = lua_tostring(L, 4);
	else if (lua_istable(L, 4)) {
		title = FieldStr(L, 4, "title");
		layout = FieldStr(L, 4, "layout");
		back = FieldStr(L, 4, "back");   // rótulo do botão Voltar: a janela o esconde, a menos que seja a aba de um modo
		lua_getfield(L, 4, "preview");
		if (lua_isfunction(L, -1)) preview_ref = luaL_ref(L, LUA_REGISTRYINDEX);
		else lua_pop(L, 1);
	}
	struct RefGuard {
		lua_State *L;
		int &ref;
		~RefGuard() { if (ref != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, ref); }
	} ref_guard{L, preview_ref};
	bool want_preview = preview_ref != LUA_NOREF && !wxIsMainThread();

	auto make_page = [&]() -> Page {
		if (m.buttons.empty()) {
			m.buttons.push_back({"", "ok", wxStripMenuCodes(wxGetStockLabel(wxID_OK, wxSTOCK_WITHOUT_ELLIPSIS)).utf8_string()});
			m.buttons.push_back({"", "cancel", wxStripMenuCodes(wxGetStockLabel(wxID_CANCEL, wxSTOCK_WITHOUT_ELLIPSIS)).utf8_string()});
		}
		Page page;
		page.html = KitHtml();
		page.dialog_json = ToJson(m, title, layout, want_preview, [&] {
			std::string x = StylesJsonMembers();
			if (!back.empty()) x += (x.empty() ? "" : ",") + std::string("\"back\":") + json::quote(back);
			x += (x.empty() ? "" : ",") + KaraokeJsonMember();
			return x;
		}());
		page.init_json = "{\"theme\":" + ThemeJson() + ",\"lang\":" + json::quote(KitLang()) + ",\"memo\":" + MemoJson() + ",\"dialog\":" + page.dialog_json + "}";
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
		// enquanto a janela está aberta, esta thread atende os pedidos dela (prévia, quadro do vídeo) no mesmo estado Lua
		std::string job;
		while (pend->WaitOrJob(job)) RunPreviewJob(L, m, preview_ref, pend, job);
		oc = pend->Get();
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
void SetContext(agi::Context *c) { g_context.store(c); }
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
	lua_pushcfunction(L, Guarded<Sandbox>);
	lua_setfield(L, -2, "sandbox");
	lua_setfield(L, -2, "ui");
	lua_setglobal(L, "tensho");
	// preview.lua define tensho.ui.make_preview (usa tensho.ui.sandbox)
	std::string chunk = KitFile(kUiKit_preview_lua, kUiKit_preview_lua_size);
	if (luaL_loadbuffer(L, chunk.data(), chunk.size(), "=tensho/preview.lua") == 0) {
		lua_getglobal(L, "tensho");
		lua_getfield(L, -1, "ui");
		lua_remove(L, -2);
		if (lua_pcall(L, 1, 0, 0) != 0) {
			LOG_E("tensho/ui") << "preview.lua falhou: " << (lua_isstring(L, -1) ? lua_tostring(L, -1) : "?");
			lua_pop(L, 1);
		}
	}
	else {
		LOG_E("tensho/ui") << "preview.lua nao carregou: " << (lua_isstring(L, -1) ? lua_tostring(L, -1) : "?");
		lua_pop(L, 1);
	}
}

}
