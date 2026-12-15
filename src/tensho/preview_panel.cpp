// Tensho Edition: painel "Preview do YouTube" (ver preview_panel.h).
// WebView2 direto pela API COM, ligado estaticamente (WebView2LoaderStatic.lib). Decisão do spike em
// docs/etapa-2-1-painel-preview.md do repositório do Edition.

#include "preview_panel.h"

#include "json_lite.h"
#include "preview_service.h"

#include "ass_dialogue.h"
#include "ass_entry.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include "async_video_provider.h"
#include "command/command.h"
#include "include/aegisub/context.h"
#include "options.h"
#include "persist_location.h"
#include "project.h"
#include "selection_controller.h"
#include "video_controller.h"

#include <libaegisub/log.h>
#include <libaegisub/path.h>

#include <wx/app.h>
#include <wx/dcclient.h>
#include <wx/dialog.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <wrl.h>
#include <WebView2.h>
#include <WebView2EnvironmentOptions.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;

namespace tensho {

namespace {
using Clock = std::chrono::steady_clock;

constexpr int kSashWidth = 5;
constexpr int kDebounceMs = 300;
constexpr int kMinWidth = 280;
constexpr int kSelfTestTimerId = 9701;
constexpr char kHost[] = "tensho.preview";

std::map<agi::Context *, PreviewPanel *> &registry() {
	static std::map<agi::Context *, PreviewPanel *> r;
	return r;
}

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

std::string Num(double v) {
	char b[64];
	snprintf(b, sizeof(b), "%.6f", v);
	return b;
}

double MsSince(Clock::time_point t) {
	return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

/// Pasta de dados do WebView2: nunca ao lado do exe. Em modo portátil com Local Config (?user == ?data)
/// usa %LOCALAPPDATA%\TenshoEdition\webview2; senão ?user\tensho\webview2.
std::wstring UserDataFolder() {
	if (std::string e = EnvVar("TENSHO_WEBVIEW_DATA"); !e.empty()) return Widen(e);
	agi::fs::path user = config::path->Decode("?user");
	agi::fs::path data = config::path->Decode("?data");
	std::error_code ec;
	bool same = std::filesystem::equivalent(user, data, ec);
	if (!ec && !same) return (user / "tensho" / "webview2").wstring();
	PWSTR local = nullptr;
	std::filesystem::path base;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) { base = std::wstring(local); CoTaskMemFree(local); }
	else base = std::filesystem::temp_directory_path();
	return (base / "TenshoEdition" / "webview2").wstring();
}

agi::fs::path CompanionExe() {
	std::string dev = OPT_GET("Tensho/Preview/Companion Path")->GetString();
	if (!dev.empty()) return dev;
	return config::path->Decode("?data/tensho/companion/TenshoPreview.exe");
}

agi::fs::path RendererDir() {
	if (std::string e = EnvVar("TENSHO_RENDERER_DIR"); !e.empty()) return e;
	std::string dev = OPT_GET("Tensho/Preview/Renderer Path")->GetString();
	if (!dev.empty()) return dev;
	return config::path->Decode("?data/tensho/renderer");
}

std::string DiagFile() { return EnvVar("TENSHO_PREVIEW_DIAG"); }

/// URL do vídeo: cada unidade vira um host fixo (video-e.tensho -> E:\), como no companion.
std::string HostUrlForPath(std::string const& path) {
	if (path.size() < 3 || path[1] != ':') return {};
	char letter = static_cast<char>(tolower(static_cast<unsigned char>(path[0])));
	std::string url = std::string("https://video-") + letter + ".tensho";
	std::string seg;
	auto flush = [&] {
		static const char hex[] = "0123456789ABCDEF";
		url += '/';
		for (unsigned char c : seg) {
			if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') url += static_cast<char>(c);
			else { url += '%'; url += hex[c >> 4]; url += hex[c & 15]; }
		}
		seg.clear();
	};
	for (char c : path.substr(2)) {
		if (c == '\\' || c == '/') { if (!seg.empty()) flush(); }
		else seg += c;
	}
	if (!seg.empty()) flush();
	return url;
}
}

/// WebView2: ambiente, controller e a ponte de mensagens.
struct PreviewPanel::Web {
	ComPtr<ICoreWebView2Environment> env;
	ComPtr<ICoreWebView2Controller> controller;
	ComPtr<ICoreWebView2> view;
	std::shared_ptr<bool> alive = std::make_shared<bool>(true);
	std::function<void(std::string)> on_message;
	std::function<void(std::string)> on_error;
	wxWindow *host = nullptr;
	bool visible = true;

	~Web() {
		*alive = false;
		if (controller) controller->Close();
	}

	void UpdateBounds() {
		if (!controller || !host) return;
		wxSize sz = host->GetClientSize();
		RECT r{0, 0, std::max(sz.x, 1), std::max(sz.y, 1)};
		controller->put_Bounds(r);
		controller->NotifyParentWindowPositionChanged();
	}

	void SetVisible(bool v) {
		visible = v;
		if (controller) controller->put_IsVisible(v ? TRUE : FALSE);
	}

	void Fail(const char *what, HRESULT hr) {
		char b[200];
		snprintf(b, sizeof(b), "%s (0x%08lX)", what, static_cast<unsigned long>(hr));
		if (on_error) on_error(b);
	}

	void Create(wxWindow *h) {
		host = h;
		auto flag = alive;
		auto options = Make<CoreWebView2EnvironmentOptions>();
		// o vídeo é tocado sem gesto do usuário (o Aegisub manda); sem este argumento o play() é bloqueado
		std::wstring args = L"--autoplay-policy=no-user-gesture-required";
		std::string port = EnvVar("TENSHO_PREVIEW_DEBUG_PORT");   // só para os testes de fumaça (CDP)
		if (!port.empty()) args += L" --remote-debugging-port=" + Widen(port);
		options->put_AdditionalBrowserArguments(args.c_str());

		std::wstring data = UserDataFolder();
		std::error_code ec;
		std::filesystem::create_directories(data, ec);

		HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, data.c_str(), options.Get(),
			Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
				[this, flag](HRESULT result, ICoreWebView2Environment *e) -> HRESULT {
					if (!*flag) return S_OK;
					if (FAILED(result) || !e) { Fail("WebView2 indisponível (o runtime Evergreen está instalado?)", result); return S_OK; }
					env = e;
					env->CreateCoreWebView2Controller(reinterpret_cast<HWND>(host->GetHWND()),
						Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
							[this, flag](HRESULT r2, ICoreWebView2Controller *c) -> HRESULT {
								if (!*flag) return S_OK;
								if (FAILED(r2) || !c) { Fail("não foi possível criar o controle WebView2", r2); return S_OK; }
								controller = c;
								OnController();
								return S_OK;
							}).Get());
					return S_OK;
				}).Get());
		if (FAILED(hr)) Fail("WebView2 indisponível (o runtime Evergreen está instalado?)", hr);
	}

	void OnController() {
		controller->get_CoreWebView2(&view);
		controller->put_IsVisible(visible ? TRUE : FALSE);
		ComPtr<ICoreWebView2Controller2> c2;
		if (SUCCEEDED(controller.As(&c2))) {
			COREWEBVIEW2_COLOR bg{255, 15, 15, 15};
			c2->put_DefaultBackgroundColor(bg);
		}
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

		ComPtr<ICoreWebView2_3> v3;
		if (SUCCEEDED(view.As(&v3))) {
			std::wstring renderer = RendererDir().wstring();
			v3->SetVirtualHostNameToFolderMapping(Widen(kHost).c_str(), renderer.c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
			// o WebView2 só serve hosts mapeados ANTES da primeira navegação: uma unidade por host
			DWORD drives = GetLogicalDrives();
			for (int i = 0; i < 26; ++i) {
				if (!(drives & (1u << i))) continue;
				wchar_t root[] = {static_cast<wchar_t>(L'A' + i), L':', L'\\', 0};
				UINT type = GetDriveTypeW(root);
				if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE) continue;
				std::wstring name = std::wstring(L"video-") + static_cast<wchar_t>(L'a' + i) + L".tensho";
				v3->SetVirtualHostNameToFolderMapping(name.c_str(), root, COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
			}
		}

		EventRegistrationToken tok;
		auto flag = alive;
		// a página é só nossa: nada de navegar para fora do host mapeado
		view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
			[](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *a) -> HRESULT {
				LPWSTR uri = nullptr;
				a->get_Uri(&uri);
				std::string u = uri ? Narrow(uri) : std::string();
				if (uri) CoTaskMemFree(uri);
				if (u.rfind("https://tensho.preview/", 0) != 0) a->put_Cancel(TRUE);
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
					if (on_message) on_message(std::move(msg));
				}
				return S_OK;
			}).Get(), &tok);
		// Tab saindo da página: devolve o foco ao Aegisub
		controller->add_MoveFocusRequested(Callback<ICoreWebView2MoveFocusRequestedEventHandler>(
			[this, flag](ICoreWebView2Controller *, ICoreWebView2MoveFocusRequestedEventArgs *a) -> HRESULT {
				a->put_Handled(TRUE);
				if (*flag && host) {
					wxWindow *h = host;
					wxTheApp->CallAfter([h, flag] { if (*flag) { if (wxWindow *p = wxGetTopLevelParent(h)) p->SetFocus(); } });
				}
				return S_OK;
			}).Get(), &tok);

		view->Navigate((std::wstring(L"https://") + Widen(kHost) + L"/index.html").c_str());
	}

	void Post(std::string const& json) {
		if (view) view->PostWebMessageAsJson(Widen(json).c_str());
	}
};

/// Roteiro do teste de fumaça (TENSHO_PREVIEW_SELFTEST=1): faz dentro do próprio Aegisub o que um usuário faria.
struct PreviewPanel::SelfTest {
	enum Step { WaitReady, WaitSeekAck, Playing, WaitEditAck, Layout, Done } step = WaitReady;
	wxTimer timer;
	Clock::time_point started = Clock::now(), step_started = Clock::now();
	int ytt_rev_seen = 0, ytt_rev_target = 0, edit_post_no = 0;
	int time_msgs = 0, play_msgs_start = 0;
	double last_shown = -1, last_host = -1;
	double expected_t = 0;
	int seek_frame = 0, samples = 0, layout_step = 0;
	std::string last_render;
	explicit SelfTest(wxEvtHandler *owner) : timer(owner, kSelfTestTimerId) {}
	void Next(Step s) { step = s; step_started = Clock::now(); }
};

PreviewPanel *PreviewPanel::Get(agi::Context *c) {
	auto it = registry().find(c);
	return it == registry().end() ? nullptr : it->second;
}

PreviewPanel::PreviewPanel(agi::Context *context, wxWindow *parent, wxSizer *top_sizer)
: wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxCLIP_CHILDREN | wxWANTS_CHARS)
, context(context)
, main_parent(parent)
, top_sizer(top_sizer)
, commit_timer(this)
, time_timer(this)
, poll_timer(this)
{
	registry()[context] = this;
	SetBackgroundStyle(wxBG_STYLE_PAINT);
	SetBackgroundColour(wxColour(15, 15, 15));
	Bind(wxEVT_PAINT, [this](wxPaintEvent &) { wxPaintDC dc(this); dc.SetBackground(wxBrush(wxColour(15, 15, 15))); dc.Clear(); });
	Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) {});

	width = std::max(kMinWidth, static_cast<int>(OPT_GET("Tensho/Preview/Width")->GetInt()));
	SetMinSize(wxSize(width, 300));

	sash = new wxWindow(this, wxID_ANY, wxDefaultPosition, wxSize(kSashWidth, -1));
	sash->SetBackgroundColour(wxColour(60, 60, 60));
	sash->SetCursor(wxCursor(wxCURSOR_SIZEWE));
	host = new wxWindow(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxCLIP_CHILDREN | wxWANTS_CHARS);
	host->SetBackgroundStyle(wxBG_STYLE_PAINT);
	host->SetBackgroundColour(wxColour(15, 15, 15));
	host->Bind(wxEVT_PAINT, [this](wxPaintEvent &) { wxPaintDC dc(host); dc.SetBackground(wxBrush(wxColour(15, 15, 15))); dc.Clear(); });
	host->Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) {});
	host->Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent &e) {
		if (web && web->controller) web->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
		e.Skip();
	});
	host->Bind(wxEVT_SIZE, [this](wxSizeEvent &e) { if (web) web->UpdateBounds(); e.Skip(); });

	sash->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &e) {
		dragging = true;
		drag_x = sash->ClientToScreen(e.GetPosition()).x;
		sash->CaptureMouse();
	});
	sash->Bind(wxEVT_MOTION, [this](wxMouseEvent &e) {
		if (!dragging) return;
		int x = sash->ClientToScreen(e.GetPosition()).x;
		width = std::max(kMinWidth, width + (drag_x - x));   // puxar para a esquerda alarga
		drag_x = x;
		SetMinSize(wxSize(width, GetMinSize().y));
		this->top_sizer->Layout();
		main_parent->Layout();
	});
	sash->Bind(wxEVT_LEFT_UP, [this](wxMouseEvent &) {
		if (!dragging) return;
		dragging = false;
		if (sash->HasCapture()) sash->ReleaseMouse();
		Persist();
	});
	sash->Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent &) { dragging = false; });

	Bind(wxEVT_SIZE, &PreviewPanel::OnSize, this);
	// debounce vencido: a legenda parou de mudar
	Bind(wxEVT_TIMER, [this](wxTimerEvent &) { RequestConvert(); }, commit_timer.GetId());
	Bind(wxEVT_TIMER, [this](wxTimerEvent &) { SendTime(true); }, time_timer.GetId());
	Bind(wxEVT_TIMER, [this, context](wxTimerEvent &) {
		if (!visible || !page_ready || !context->project->VideoProvider() || !context->project->Timecodes().IsLoaded()) return;
		if (context->videoController->IsPlaying() != last_playing) SendTime(true);   // play/stop não gera sinal próprio
	}, poll_timer.GetId());
	Bind(wxEVT_TIMER, [this](wxTimerEvent &) { StepSelfTest(); }, kSelfTestTimerId);

	connections.push_back(context->ass->AddCommitListener(&PreviewPanel::OnCommit, this));
	connections.push_back(context->videoController->AddSeekListener([this](int) { if (visible) SendTime(false); }));
	connections.push_back(context->project->AddVideoProviderListener(&PreviewPanel::OnVideoProvider, this));
	// o fps/timecodes so ficam prontos depois do aviso do provider
	connections.push_back(context->project->AddTimecodesListener([this](agi::vfr::Framerate const&) { if (visible) { PushFps(); SendTime(true); } }));

	floating = OPT_GET("Tensho/Preview/Detached")->GetBool();
	top_sizer->Insert(1, this, 0, wxEXPAND);
	top_sizer->Show(this, false);
	Hide();

	if (OPT_GET("Tensho/Preview/Visible")->GetBool())
		wxTheApp->CallAfter([this] { SetVisible(true); });   // depois de a janela principal estar de pé
}

PreviewPanel::~PreviewPanel() {
	registry().erase(context);
	connections.clear();
	commit_timer.Stop();
	time_timer.Stop();
	poll_timer.Stop();
	selftest.reset();
	web.reset();       // fecha o WebView2 antes do serviço e da janela
	service.reset();
}

void PreviewPanel::Persist() {
	OPT_SET("Tensho/Preview/Visible")->SetBool(visible);
	OPT_SET("Tensho/Preview/Detached")->SetBool(floating);
	OPT_SET("Tensho/Preview/Width")->SetInt(width);
}

void PreviewPanel::Diag(std::string const& text) {
	std::string f = DiagFile();
	if (f.empty()) return;
	SYSTEMTIME st;
	GetLocalTime(&st);
	char ts[48];
	snprintf(ts, sizeof(ts), "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
	std::ofstream out(std::filesystem::path(Widen(f)), std::ios::app | std::ios::binary);
	out << ts << text << "\n";
}

// ---- visibilidade, layout, solto/acoplado ----
void PreviewPanel::SetVisible(bool v) {
	visible = v;
	if (v) {
		if (!service) service = std::make_unique<PreviewService>([] { return CompanionExe(); });
		EnsureWeb();
		if (floating) Float(); else Dock();
		poll_timer.Start(100);
		if (dirty || !have_ytt) { commit_stamp = Clock::now(); RequestConvert(); }
		SendTime(true);
		if (!EnvVar("TENSHO_PREVIEW_SELFTEST").empty() && !selftest) StartSelfTest();
	}
	else {
		poll_timer.Stop();
		commit_timer.Stop();
		if (float_dialog) {
			wxDialog *d = float_dialog;
			float_dialog = nullptr;
			d->GetSizer()->Detach(this);
			Reparent(main_parent);
			top_sizer->Insert(1, this, 0, wxEXPAND);
			d->Destroy();
		}
		top_sizer->Show(this, false);
		Hide();
		if (web) web->SetVisible(false);
		main_parent->Layout();
	}
	Persist();
}

void PreviewPanel::Dock() {
	if (float_dialog) {
		wxDialog *d = float_dialog;
		float_dialog = nullptr;
		d->GetSizer()->Detach(this);
		Reparent(main_parent);
		top_sizer->Insert(1, this, 0, wxEXPAND);
		d->Destroy();
	}
	sash->Show();
	SetMinSize(wxSize(width, 300));
	top_sizer->Show(this, true);
	Show();
	main_parent->Layout();
	ApplyLayout();
	if (web) web->SetVisible(true);
}

void PreviewPanel::Float() {
	if (float_dialog) return;
	top_sizer->Detach(this);
	auto *dlg = new wxDialog(context->parent, wxID_ANY, "Preview do YouTube", wxDefaultPosition, wxSize(720, 520),
	                         wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX | wxMINIMIZE_BOX | wxWANTS_CHARS);
	float_dialog = dlg;
	Reparent(dlg);
	sash->Hide();
	SetMinSize(wxSize(100, 100));
	auto *s = new wxBoxSizer(wxVERTICAL);
	s->Add(this, 1, wxEXPAND);
	dlg->SetSizer(s);
	// o PersistLocation guarda posição e tamanho da janela solta
	auto persist = std::make_shared<PersistLocation>(dlg, "Tensho/Preview/Float", true);
	dlg->Bind(wxEVT_CLOSE_WINDOW, [this, persist](wxCloseEvent &) {
		// fechar a janela solta devolve o preview ao painel (como o vídeo destacado do Aegisub)
		floating = false;
		Dock();
		Persist();
	});
	top_sizer->Show(this, false);
	Show();
	dlg->Show();
	dlg->Layout();
	ApplyLayout();
	main_parent->Layout();
	if (web) web->SetVisible(true);
}

void PreviewPanel::ApplyLayout() {
	wxSize sz = GetClientSize();
	int sw = sash->IsShown() ? kSashWidth : 0;
	if (sash->IsShown()) sash->SetSize(0, 0, kSashWidth, sz.y);
	host->SetSize(sw, 0, std::max(sz.x - sw, 1), sz.y);
	if (web) web->UpdateBounds();
}

void PreviewPanel::OnSize(wxSizeEvent &e) {
	ApplyLayout();
	e.Skip();
}

void PreviewPanel::ToggleVisible() {
	SetVisible(!visible);
}

void PreviewPanel::ToggleDetached() {
	if (!visible) {
		floating = true;
		SetVisible(true);
		return;
	}
	floating = !floating;
	if (floating) Float(); else Dock();
	Persist();
}

void PreviewPanel::EnsureWeb() {
	if (web) return;
	web = std::make_unique<Web>();
	web->on_message = [this](std::string m) { OnPageMessage(m); };
	web->on_error = [this](std::string m) {
		LOG_E("tensho/preview") << m;
		Diag("ERRO WebView2: " + m);
		wxMessageBox(wxString::FromUTF8(m), "Preview do YouTube", wxOK | wxICON_ERROR);
	};
	Show();   // o HWND do host precisa existir e ter tamanho
	main_parent->Layout();
	ApplyLayout();
	web->Create(host);
}

// ---- protocolo com a página ----
void PreviewPanel::Post(std::string const& json) {
	if (web && page_ready) web->Post(json);
}

void PreviewPanel::PushFps() {
	double fps = 0;
	if (context->project->VideoProvider()) fps = context->project->Timecodes().FPS();
	if (fps > 0) Post("{\"type\":\"fps\",\"fps\":" + Num(fps) + "}");
}

void PreviewPanel::ServeVideo(std::string const& path) {
	served_path = path;
	video_url = HostUrlForPath(path);
	if (video_url.empty()) {
		Post("{\"type\":\"error\",\"text\":" + json::quote("Vídeo em local não suportado (use uma unidade local): " + path) + "}");
		return;
	}
	Post("{\"type\":\"video\",\"url\":" + json::quote(video_url) + "}");
}

void PreviewPanel::PushVideo() {
	std::string path;
	if (auto *p = context->project.get(); p && p->VideoProvider() && !agi::Path::IsDummyPath(p->VideoName()))
		path = p->VideoName().string();
	if (path != video_path) { video_path = path; proxy_tried = false; }
	if (video_path.empty()) {
		served_path.clear();
		video_url.clear();
		Post("{\"type\":\"video\",\"url\":\"\"}");
	}
	else ServeVideo(video_path);
}

void PreviewPanel::PushState() {
	Post(std::string("{\"type\":\"mode\",\"host\":true,\"diag\":") + (DiagFile().empty() ? "false" : "true") + "}");
	Post("{\"type\":\"settings\",\"view\":" + json::quote(OPT_GET("Tensho/Preview/View")->GetString()) +
	     ",\"viewer\":" + json::quote(OPT_GET("Tensho/Preview/Viewer")->GetString()) +
	     ",\"controls\":" + (OPT_GET("Tensho/Preview/Controls")->GetBool() ? "true" : "false") + "}");
	PushFps();
	PushVideo();
	if (have_ytt) {
		Post("{\"type\":\"ytt\",\"text\":" + json::quote(last_ytt) + ",\"ms\":" + Num(last_ytt_ms) + ",\"warnings\":[]}");
		++ytt_posts;
	}
	SendTime(true);
}

void PreviewPanel::SendTime(bool force) {
	if (!visible || !page_ready) return;
	// durante a abertura do video o provider ja existe mas os timecodes ainda nao (Project::DoLoadVideo)
	if (!context->project->VideoProvider() || !context->project->Timecodes().IsLoaded()) return;
	bool playing = context->videoController->IsPlaying();
	auto now = Clock::now();
	// no máximo ~60 mensagens/s; o que for atrasado sai no timer, e o último valor nunca se perde
	if (!force && MsSince(last_time_post) < 1000.0 / 60.0 && playing == last_playing) {
		if (!time_timer.IsRunning()) time_timer.StartOnce(17);
		return;
	}
	time_timer.Stop();
	last_time_post = now;
	last_playing = playing;
	int frame = context->videoController->GetFrameN();
	double t = context->videoController->TimeAtFrame(frame) / 1000.0;
	Post("{\"type\":\"time\",\"t\":" + Num(t) + ",\"playing\":" + (playing ? "true" : "false") + "}");
}

void PreviewPanel::OnVideoProvider(AsyncVideoProvider *) {
	if (!visible) return;
	proxy_tried = false;
	PushFps();
	PushVideo();
	SendTime(true);
}

void PreviewPanel::OnCommit(int type, const AssDialogue *) {
	if (type == AssFile::COMMIT_EXTRADATA) return;   // dobras: nada muda no preview
	dirty = true;
	if (!visible) return;
	commit_stamp = Clock::now();
	commit_timer.StartOnce(kDebounceMs);   // reinicia a cada commit: só converte quando para de mudar
}

std::string PreviewPanel::SerializeAss() const {
	// o mesmo que o salvar do Aegisub grava (AssSubtitleFormat::WriteFile), mas em memória e sem anexos
	std::string out = "[Script Info]\n; Script generated by Aegisub (Tensho preview)\n";
	AssEntryGroup group = AssEntryGroup::INFO;
	auto format = [](AssEntryGroup g) -> const char * {
		if (g == AssEntryGroup::DIALOGUE)
			return "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";
		if (g == AssEntryGroup::STYLE)
			return "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n";
		return nullptr;
	};
	auto write = [&](auto const& list) {
		for (auto const& line : list) {
			if (line.Group() != group) {
				out += "\n";
				out += line.GroupHeader();
				out += "\n";
				if (const char *f = format(line.Group())) out += f;
				group = line.Group();
			}
			out += line.GetEntryData();
			out += "\n";
		}
	};
	write(context->ass->Info);
	write(context->ass->Styles);
	write(context->ass->Events);
	return out;
}

void PreviewPanel::RequestConvert() {
	if (!visible || !service) return;
	dirty = false;
	if (commit_stamp == Clock::time_point{}) commit_stamp = Clock::now();
	auto stamp = commit_stamp;
	Post("{\"type\":\"status\",\"text\":\"convertendo…\"}");
	service->Convert(SerializeAss(), [this, stamp](PreviewService::ConvertResult const& r) {
		Post("{\"type\":\"status\",\"text\":\"\"}");
		if (!r.ok) {
			Diag("conversão falhou: " + r.error);
			Post("{\"type\":\"error\",\"text\":" + json::quote(r.error) + "}");
			return;
		}
		last_ytt = r.ytt;
		last_ytt_ms = r.service_ms;
		have_ytt = true;
		char b[256];
		snprintf(b, sizeof(b), "ytt pronto: %zu bytes, servico=%.0f ms, ida-e-volta=%.0f ms, commit->ytt=%.0f ms",
		         r.ytt.size(), r.service_ms, r.round_trip_ms, MsSince(stamp));
		Diag(b);
		Post("{\"type\":\"error\",\"text\":\"\"}");
		Post("{\"type\":\"ytt\",\"text\":" + json::quote(r.ytt) + ",\"ms\":" + Num(r.service_ms) + ",\"warnings\":[]}");
		++ytt_posts;
		// teste de fumaca: so conta como "edicao chegou" a conversao que ja traz o marcador da edicao
		if (selftest && selftest->step == SelfTest::WaitEditAck && selftest->edit_post_no == 0 && r.ytt.find("ZQX") != std::string::npos)
			selftest->edit_post_no = ytt_posts;
	});
}

void PreviewPanel::OnCommand(std::string const& action, double t, int dir) {
	if (!DiagFile().empty()) { char b[120]; snprintf(b, sizeof(b), "comando da pagina: %s t=%.3f dir=%d", action.c_str(), t, dir); Diag(b); }
	auto *vc = context->videoController.get();
	if (!context->project->VideoProvider() || !context->project->Timecodes().IsLoaded()) return;
	if (action == "seek") vc->JumpToFrame(vc->FrameAtTime(static_cast<int>(t * 1000.0 + 0.5)));
	else if (action == "step") {
		if (vc->IsPlaying()) vc->Stop();
		vc->JumpToFrame(vc->GetFrameN() + (dir < 0 ? -1 : 1));
	}
	else if (action == "toggle") vc->Play();   // Play() já alterna entre tocar e parar
	else if (action == "pause") vc->Stop();
	SendTime(true);
}

void PreviewPanel::OnVideoError() {
	Diag("a pagina nao toca o video; proxy_tried=" + std::string(proxy_tried ? "1" : "0"));
	if (video_path.empty()) return;
	if (proxy_tried) {
		Post("{\"type\":\"error\",\"text\":\"O proxy gerado também não toca. Veja o vídeo original.\"}");
		return;
	}
	if (served_path != video_path || !service) return;
	proxy_tried = true;
	std::string original = video_path;
	Post("{\"type\":\"status\",\"text\":\"gerando proxy 720p… 0%\"}");
	service->Proxy(original, [this, original](PreviewService::ProxyResult const& r) {
		if (original != video_path) return;   // o usuário trocou de vídeo
		if (!r.done) {
			Post("{\"type\":\"status\",\"text\":\"gerando proxy 720p… " + std::to_string(static_cast<int>(r.progress * 100)) + "%\"}");
			return;
		}
		Post("{\"type\":\"status\",\"text\":\"\"}");
		Diag(r.ok ? "proxy pronto: " + r.path : "proxy falhou: " + r.error);
		if (r.ok) ServeVideo(r.path);
		else Post("{\"type\":\"error\",\"text\":" + json::quote("Falha ao gerar o proxy: " + r.error) + "}");
	});
}

void PreviewPanel::OnPageMessage(std::string const& text) {
	json::Object o;
	if (!json::parse_object(text, o)) return;
	auto str = [&](const char *k) -> std::string { auto it = o.find(k); return it != o.end() ? it->second.str : std::string(); };
	auto num = [&](const char *k) -> double { auto it = o.find(k); return it != o.end() ? it->second.num : 0.0; };
	std::string type = str("type");

	if (type == "ready") {
		page_ready = true;
		PushState();
		Diag("pagina pronta");
	}
	else if (type == "settings") {
		if (!str("view").empty()) OPT_SET("Tensho/Preview/View")->SetString(str("view"));
		if (!str("viewer").empty()) OPT_SET("Tensho/Preview/Viewer")->SetString(str("viewer"));
		if (auto it = o.find("controls"); it != o.end() && it->second.kind == json::Value::Bool)
			OPT_SET("Tensho/Preview/Controls")->SetBool(it->second.boolean);
	}
	else if (type == "cmd") OnCommand(str("action"), num("t"), static_cast<int>(num("dir")));
	else if (type == "videoError") OnVideoError();
	else if (type == "diag") {
		std::string what = str("what");
		if (what == "ytt") {
			char b[200];
			snprintf(b, sizeof(b), "pagina recebeu ytt rev=%d eventos=%d (commit->pagina=%.0f ms)",
			         static_cast<int>(num("rev")), static_cast<int>(num("events")), MsSince(commit_stamp));
			Diag(b);
			if (selftest) selftest->ytt_rev_seen = static_cast<int>(num("rev"));
		}
		else if (what == "time") {
			if (selftest) { ++selftest->time_msgs; selftest->last_shown = num("shown"); selftest->last_host = num("host"); }
		}
		else if (what == "render") {
			if (selftest) selftest->last_render = str("text");
		}
	}
}

// ---- teste de fumaça ----
void PreviewPanel::StartSelfTest() {
	selftest = std::make_unique<SelfTest>(this);
	selftest->timer.Start(200);
	Diag("SELFTEST iniciado");
}

void PreviewPanel::StepSelfTest() {
	auto &st = *selftest;
	auto *vc = context->videoController.get();
	double el = MsSince(st.step_started);
	char b[400];
	switch (st.step) {
	case SelfTest::WaitReady:
		if (page_ready && have_ytt && st.ytt_rev_seen > 0 && context->project->VideoProvider() && context->project->Timecodes().IsLoaded() && MsSince(st.started) > 3000) {
			snprintf(b, sizeof(b), "SELFTEST 1/4 ytt chegou na pagina (rev=%d, %.0f ms desde o inicio)", st.ytt_rev_seen, MsSince(st.started));
			Diag(b);
			int frames = context->project->VideoProvider()->GetFrameCount();
			st.seek_frame = std::min(frames - 1, static_cast<int>(context->project->VideoProvider()->GetFPS().FPS() * 2.0));
			st.expected_t = vc->TimeAtFrame(st.seek_frame) / 1000.0;
			st.time_msgs = 0;
			st.last_host = -1;
			vc->JumpToFrame(st.seek_frame);
			st.Next(SelfTest::WaitSeekAck);
		}
		else if (el > 240000) {
			snprintf(b, sizeof(b), "SELFTEST FALHOU: nao ficou pronto em 240 s (page_ready=%d have_ytt=%d rev=%d provider=%d timecodes=%d)", page_ready ? 1 : 0, have_ytt ? 1 : 0,
			         st.ytt_rev_seen, context->project->VideoProvider() ? 1 : 0, context->project->Timecodes().IsLoaded() ? 1 : 0);
			Diag(b);
			st.timer.Stop();
		}
		else if (static_cast<int>(el / 5000) > st.samples) {
			++st.samples;
			snprintf(b, sizeof(b), "SELFTEST aguardando: page_ready=%d have_ytt=%d rev=%d provider=%d timecodes=%d", page_ready ? 1 : 0, have_ytt ? 1 : 0,
			         st.ytt_rev_seen, context->project->VideoProvider() ? 1 : 0, context->project->Timecodes().IsLoaded() ? 1 : 0);
			Diag(b);
		}
		break;
	case SelfTest::WaitSeekAck:
		if (st.time_msgs > 0 && std::fabs(st.last_host - st.expected_t) < 0.001 && std::fabs(st.last_shown - st.expected_t) < 0.05) {
			snprintf(b, sizeof(b), "SELFTEST 2/4 seek: frame %d, host=%.3f s, pagina mostra %.3f s, legenda='%s'",
			         st.seek_frame, st.last_host, st.last_shown, st.last_render.c_str());
			Diag(b);
			st.play_msgs_start = st.time_msgs;
			st.samples = 0;
			vc->Play();
			st.Next(SelfTest::Playing);
		}
		else if (el > 10000) {
			snprintf(b, sizeof(b), "SELFTEST FALHOU no seek: esperado %.3f, host=%.3f, pagina=%.3f, msgs=%d", st.expected_t, st.last_host, st.last_shown, st.time_msgs);
			Diag(b);
			st.timer.Stop();
		}
		break;
	case SelfTest::Playing:
		if (static_cast<int>(el / 500) > st.samples) {
			++st.samples;
			snprintf(b, sizeof(b), "SELFTEST play: +%.0f ms tocando=%d frame=%d", el, vc->IsPlaying() ? 1 : 0, vc->GetFrameN());
			Diag(b);
		}
		if (el > 1500) {
			bool was_playing = vc->IsPlaying();
			vc->Stop();
			snprintf(b, sizeof(b), "SELFTEST 3/4 play: tocando=%d, %d mensagens de tempo em 1,5 s, ultimo host=%.3f pagina=%.3f",
			         was_playing ? 1 : 0, st.time_msgs - st.play_msgs_start, st.last_host, st.last_shown);
			Diag(b);
			// por ultimo, edita a primeira fala (um commit como o de digitar na caixa de edicao)
			if (EnvVar("TENSHO_PREVIEW_SELFTEST") == "noedit" || context->ass->Events.empty()) {
				Diag("SELFTEST CONCLUIDO");
				st.Next(SelfTest::Done);
				st.timer.Stop();
				break;
			}
			// a fala que a pagina esta mostrando (a primeira da lista pode ser comentario ou nao aparecer no tempo atual)
			AssDialogue *line = nullptr;
			int now_ms = vc->TimeAtFrame(vc->GetFrameN());
			for (auto &l : context->ass->Events) {
				if (l.Comment) continue;
				if (!line) line = &l;
				if (static_cast<int>(l.Start) <= now_ms && static_cast<int>(l.End) > now_ms) { line = &l; break; }
			}
			if (!line) line = &context->ass->Events.front();
			context->selectionController->SetSelectionAndActive({line}, line);   // como quando o usuario clica na linha
			line->Text = line->Text.get() + "ZQX";
			context->ass->Commit(_("selftest"), AssFile::COMMIT_DIAG_TEXT, -1, line);
			st.Next(SelfTest::WaitEditAck);
		}
		break;
	case SelfTest::WaitEditAck:
		if (st.edit_post_no > 0 && st.ytt_rev_seen >= st.edit_post_no) {
			snprintf(b, sizeof(b), "SELFTEST 4/4 edicao: novo ytt na pagina %.0f ms depois do commit (rev=%d)", MsSince(commit_stamp), st.ytt_rev_seen);
			Diag(b);
			st.Next(SelfTest::Layout);
		}
		else if (el > 10000) { Diag("SELFTEST FALHOU: a edicao nao gerou novo ytt em 10 s"); st.timer.Stop(); }
		break;
	case SelfTest::Layout:
		// comandos registrados: soltar, acoplar, esconder e mostrar, com 1 s entre cada um
		if (el > 1000) {
			static const char *cmds[] = {"tensho/preview/detach", "tensho/preview/detach", "tensho/preview/toggle", "tensho/preview/toggle"};
			if (st.layout_step > 0) {
				snprintf(b, sizeof(b), "SELFTEST layout apos '%s': visivel=%d solto=%d janela_solta=%d web_ok=%d", cmds[st.layout_step - 1],
				         visible ? 1 : 0, floating ? 1 : 0, float_dialog ? 1 : 0, web && web->controller ? 1 : 0);
				Diag(b);
			}
			if (st.layout_step < 4) {
				cmd::call(cmds[st.layout_step], context);
				++st.layout_step;
				st.step_started = Clock::now();
			}
			else {
				config::opt->Flush();   // grava o config.json agora (o teste termina o processo pelo PID)
				Diag("SELFTEST CONCLUIDO");
				st.Next(SelfTest::Done);
				st.timer.Stop();
			}
		}
		break;
	case SelfTest::Done:
		st.timer.Stop();
		break;
	}
}

}
