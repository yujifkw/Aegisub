// Tensho Edition: botão "Atualizar" da barra principal (ver update_button.h).

#include "update_button.h"
#include "update_core.h"

#include "icons.h"
#include "preview_panel.h"
#include "skin.h"
#include "theme.h"

#include "command/command.h"
#include "include/aegisub/context.h"
#include "options.h"
#include "subs_controller.h"

#include <libaegisub/exception.h>
#include <libaegisub/log.h>

#include <wx/app.h>
#include <wx/control.h>
#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/dcgraph.h>
#include <wx/intl.h>
#include <wx/msgdlg.h>
#include <wx/settings.h>
#include <wx/timer.h>
#include <wx/toolbar.h>
#include <wx/utils.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>
#include <tlhelp32.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>

namespace tensho::update {

namespace {

constexpr int kFirstCheckMs = 4000;                 ///< deixa o Aegisub abrir primeiro
constexpr int kRecheckMs = 6 * 60 * 60 * 1000;      ///< para quem deixa o programa aberto por dias
const char *kReleases = "https://github.com/yujifkw/Aegisub-Tensho-Edition/releases/latest";

enum class Phase { Hidden, Available, Downloading, Ready };

class UpdateButton;

/// Estado do programa, e não do botão: mostrar e esconder a barra recria o botão.
struct State {
	Phase phase = Phase::Hidden;
	Message found;
	int percent = 0;
	std::string setup, sha256;
	UpdateButton *button = nullptr;
	bool checking = false;
};
State &state() { static State s; return s; }

bool Portuguese() {
	try { return OPT_GET("App/Language")->GetString().rfind("pt", 0) == 0; }
	catch (agi::Exception const&) { return false; }
}

std::wstring Lang() { return Portuguese() ? L" --lang pt" : L" --lang en"; }

/// Roda o companion numa thread; cada linha JSON chega na thread da interface e `on_end` avisa que ele terminou.
void RunCompanion(std::wstring args, std::function<void(Message const&)> on_line, std::function<void()> on_end) {
	std::filesystem::path exe = CompanionExePath();
	std::thread([exe, args, on_line, on_end] {
		auto post = [](std::function<void()> fn) { if (wxTheApp) wxTheApp->CallAfter(fn); };
		SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
		HANDLE out_r = nullptr, out_w = nullptr;
		if (!CreatePipe(&out_r, &out_w, &sa, 0)) { post(on_end); return; }
		SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
		STARTUPINFOW si{};
		si.cb = sizeof(si);
		si.dwFlags = STARTF_USESTDHANDLES;
		si.hStdOutput = out_w;
		si.hStdError = out_w;
		PROCESS_INFORMATION pi{};
		std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
		BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
		CloseHandle(out_w);
		if (ok) {
			std::string text;
			char buf[4096];
			DWORD got = 0;
			while (ReadFile(out_r, buf, sizeof(buf), &got, nullptr) && got > 0) {
				text.append(buf, got);
				for (size_t nl; (nl = text.find('\n')) != std::string::npos; text.erase(0, nl + 1)) {
					Message m;
					if (Parse(std::string_view(text).substr(0, nl), m)) post([on_line, m] { on_line(m); });
				}
			}
			CloseHandle(pi.hProcess);
			CloseHandle(pi.hThread);
		}
		CloseHandle(out_r);
		post(on_end);
	}).detach();
}

/// Outra janela deste mesmo aegisub.exe aberta: o instalador não conseguiria trocar os arquivos.
bool AnotherWindowOpen() {
	wchar_t own[MAX_PATH * 4]{};
	GetModuleFileNameW(nullptr, own, static_cast<DWORD>(std::size(own)));
	HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snap == INVALID_HANDLE_VALUE) return false;
	bool found = false;
	PROCESSENTRY32W e{};
	e.dwSize = sizeof(e);
	for (BOOL more = Process32FirstW(snap, &e); more && !found; more = Process32NextW(snap, &e)) {
		if (e.th32ProcessID == GetCurrentProcessId() || _wcsicmp(e.szExeFile, L"aegisub.exe") != 0) continue;
		HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
		if (!p) continue;
		wchar_t path[MAX_PATH * 4]{};
		DWORD len = static_cast<DWORD>(std::size(path));
		if (QueryFullProcessImageNameW(p, 0, path, &len) && _wcsicmp(path, own) == 0) found = true;
		CloseHandle(p);
	}
	CloseHandle(snap);
	return found;
}

class UpdateButton final : public wxControl {
	wxToolBar *bar;
	agi::Context *context;
	int theme_listener = 0;
	bool hover = false;
	bool compact = false;   ///< sem espaço na barra: só o ícone

	wxString Label() const {
		State const& s = state();
		switch (s.phase) {
			case Phase::Downloading: return wxString::Format(_("Downloading %d%%"), s.percent);
			case Phase::Ready: return _("Restart to update");
			default: return wxString::Format(_("Update to v%s"), wxString::FromUTF8(s.found.version));
		}
	}

	wxSize SizeFor(bool icon_only) const {
		wxClientDC dc(const_cast<UpdateButton *>(this));
		dc.SetFont(GetFont());
		int h = dc.GetCharHeight() + FromDIP(10);
		if (icon_only) return wxSize(h + FromDIP(4), h);
		// a largura não dança enquanto a porcentagem muda
		wxString text = state().phase == Phase::Downloading ? wxString::Format(_("Downloading %d%%"), 100) : Label();
		return wxSize(dc.GetTextExtent(text).x + FromDIP(16 + 6 + 20), h);
	}

	void OnPaint(wxPaintEvent &) {
		wxAutoBufferedPaintDC bdc(this);   // sem piscar enquanto a porcentagem muda
		wxGCDC dc(bdc);
		theme::Palette const& p = theme::Ui();
		wxSize sz = GetClientSize();
		// o mesmo fundo que a barra tem em cada tema (skin::ToolbarCustomDraw)
		dc.SetBackground(wxBrush(theme::IsDark() ? bar->GetParent()->GetBackgroundColour() : wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE)));
		dc.Clear();

		bool busy = state().phase == Phase::Downloading;
		// o destaque escurecido segura o texto branco nos temas claro e escuro
		wxColour fill = skin::Blend(p.accent, *wxBLACK, hover && !busy ? 0.10 : 0.22);
		dc.SetPen(*wxTRANSPARENT_PEN);
		dc.SetBrush(wxBrush(busy ? skin::Blend(fill, *wxBLACK, 0.45) : fill));
		dc.DrawRoundedRectangle(wxRect(sz), FromDIP(6));
		if (busy && state().percent > 0) {
			dc.SetClippingRegion(0, 0, sz.x * std::min(state().percent, 100) / 100, sz.y);
			dc.SetBrush(wxBrush(fill));
			dc.DrawRoundedRectangle(wxRect(sz), FromDIP(6));
			dc.DestroyClippingRegion();
		}

		wxColour ink = *wxWHITE;
		wxBitmap icon = icons::ById("download", 16, ink).GetBitmapFor(this);
		wxSize is = icon.IsOk() ? icon.GetLogicalSize() : wxSize();
		if (icon.IsOk()) dc.DrawBitmap(icon, compact ? (sz.x - is.x) / 2 : FromDIP(10), (sz.y - is.y) / 2, true);
		if (compact) return;
		dc.SetFont(GetFont());
		dc.SetTextForeground(ink);
		wxString text = Label();
		dc.DrawText(text, FromDIP(10 + 16 + 6), (sz.y - dc.GetTextExtent(text).y) / 2);
	}

	/// Encosta o botão na direita da barra; se ele cobriria os outros botões, fica só o ícone.
	void Place() {
		bool visible = state().phase != Phase::Hidden;
		if (visible) {
			HWND hwnd = static_cast<HWND>(bar->GetHandle());
			int last = 0;
			RECT rc{};
			if (int n = static_cast<int>(SendMessageW(hwnd, TB_BUTTONCOUNT, 0, 0)); n > 0 && SendMessageW(hwnd, TB_GETITEMRECT, n - 1, reinterpret_cast<LPARAM>(&rc)))
				last = rc.right;
			wxSize area = bar->GetClientSize();
			const int margin = FromDIP(8);
			wxSize size = SizeFor(false);
			compact = area.x - margin - size.x < last + margin;
			if (compact) size = SizeFor(true);
			SetSize(area.x - margin - size.x, std::max(0, (area.y - size.y) / 2), size.x, size.y);
			SetToolTip(state().phase == Phase::Downloading ? _("You can keep working while the update downloads.")
				: state().phase == Phase::Ready ? _("The update was downloaded. Click to restart Aegisub and install it.")
				: compact ? Label() : _("There is a new version of Aegisub Tensho Edition"));
			Raise();
		}
		Show(visible);
		Refresh(false);
	}

	void OnClick() {
		switch (state().phase) {
			case Phase::Available: Offer(); break;
			case Phase::Ready: Restart(); break;
			default: break;
		}
	}

	void Offer() {
		Message const m = state().found;
		wxString version = wxString::FromUTF8(m.version);
		wxString how = m.kind == Kind::Full ? _("The download runs while you work. When it is done, the button changes to Restart to update, and nothing is installed until you click it. Your settings, automations and projects are kept.")
			: m.kind == Kind::Scripts ? _("Only the automation scripts changed: Aegisub does not need to close.")
			: _("This version has to be installed by hand, from the releases page.");
		wxMessageDialog dlg(context->parent, wxString::Format(_("Aegisub Tensho Edition %s is available"), version), _("Update"), wxYES_NO | wxICON_INFORMATION);
		wxString notes = wxString::FromUTF8(PlainNotes(m.notes, 14));
		dlg.SetExtendedMessage(notes.empty() ? how : notes + "\n\n" + how);
		dlg.SetYesNoLabels(m.kind == Kind::Manual ? _("Open the page") : _("Update"), _("Later"));
		if (dlg.ShowModal() != wxID_YES) return;
		if (m.kind == Kind::Manual) { wxLaunchDefaultBrowser(kReleases); return; }
		Download();
	}

	void Download() {
		state().phase = Phase::Downloading;
		state().percent = 0;
		Place();
		RunCompanion(L"--update-download" + Lang(), [](Message const& m) {
			State &s = state();
			if (m.percent >= 0) {
				s.percent = m.percent;
				if (s.button) s.button->Refresh(false);
			}
			else if (!m.setup.empty()) {
				s.setup = m.setup;
				s.sha256 = m.sha256;
				s.phase = Phase::Ready;
				// sem caixa de diálogo aqui: ela apareceria no meio da digitação e um Enter reiniciaria o programa
				if (s.button) s.button->Place();
			}
			else if (!m.applied.empty()) {
				s.phase = Phase::Hidden;
				if (s.button) { s.button->Place(); s.button->ScriptsApplied(m.applied); }
			}
			else Failed(m.error);
		}, [] {
			// o companion saiu sem dizer como terminou
			if (state().phase == Phase::Downloading) Failed("TenshoPreview.exe");
		});
	}

	static void Failed(std::string const& why) {
		State &s = state();
		s.phase = Phase::Available;
		if (!s.button) return;
		s.button->Place();
		wxMessageBox(_("Could not download the update:") + "\n" + wxString::FromUTF8(why), _("Update"), wxOK | wxICON_ERROR, s.button->context->parent);
	}

	void ScriptsApplied(std::string const& version) {
		try { cmd::call("am/reload", context); }
		catch (agi::Exception const& e) { LOG_E("tensho/update") << e.GetMessage(); }
		wxMessageBox(wxString::Format(_("Automation scripts updated to %s."), wxString::FromUTF8(version)), _("Update"), wxOK | wxICON_INFORMATION, context->parent);
	}

	void Restart() {
		wxMessageDialog dlg(context->parent, _("The update is ready to install"), _("Update"), wxYES_NO | wxICON_QUESTION);
		dlg.SetExtendedMessage(_("Aegisub closes, installs the new version and opens again with the same subtitles. If there are unsaved changes, it asks you to save first."));
		dlg.SetYesNoLabels(_("Restart now"), _("Later"));
		if (dlg.ShowModal() != wxID_YES) return;
		if (AnotherWindowOpen()) {
			wxMessageBox(_("Close the other Aegisub Tensho Edition windows first, then click the button again."), _("Update"), wxOK | wxICON_INFORMATION, context->parent);
			return;
		}
		agi::Context *c = context;
		std::wstring setup = wxString::FromUTF8(state().setup).ToStdWstring(), sha = wxString::FromUTF8(state().sha256).ToStdWstring();
		wxWindow *top = c->parent;
		if (!top->Close()) return;   // cancelou ao ser perguntado sobre salvar
		// a janela só é destruída no próximo ciclo: o contexto ainda vale, e o nome já é o do "Salvar como", se houve um
		std::filesystem::path subs = c->subsController->Filename();
		std::error_code ec;
		std::wstring open = subs.is_absolute() && std::filesystem::exists(subs, ec) ? subs.wstring() : std::wstring();
		std::filesystem::path exe = CompanionExePath();
		std::wstring cmd = L"\"" + exe.wstring() + L"\" " + InstallArguments(setup, sha, GetCurrentProcessId(), open, Portuguese());
		STARTUPINFOW si{};
		si.cb = sizeof(si);
		PROCESS_INFORMATION pi{};
		if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
			CloseHandle(pi.hProcess);
			CloseHandle(pi.hThread);
		}
	}

public:
	UpdateButton(wxToolBar *bar, agi::Context *context)
	: bar(bar)
	, context(context)
	{
		Hide();   // antes de criar: nunca pisca na barra
		Create(bar, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		SetCursor(wxCursor(wxCURSOR_HAND));
		Bind(wxEVT_PAINT, &UpdateButton::OnPaint, this);
		Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) {});
		Bind(wxEVT_LEFT_UP, [this](wxMouseEvent &) { CallAfter([this] { OnClick(); }); });
		Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent &) { hover = true; Refresh(false); });
		Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &) { hover = false; Refresh(false); });
		// a barra nem sempre avisa quando a janela cresce: acompanha as duas, depois de o layout terminar
		bar->Bind(wxEVT_SIZE, &UpdateButton::OnBarSize, this);
		bar->GetParent()->Bind(wxEVT_SIZE, &UpdateButton::OnBarSize, this);
		// a barra se refaz ao trocar o tema: espera ela terminar
		theme_listener = theme::AddListener([this] { CallAfter([this] { Place(); }); });
		state().button = this;
		Place();
	}

	~UpdateButton() override {
		theme::RemoveListener(theme_listener);
		bar->Unbind(wxEVT_SIZE, &UpdateButton::OnBarSize, this);
		bar->GetParent()->Unbind(wxEVT_SIZE, &UpdateButton::OnBarSize, this);
		if (state().button == this) state().button = nullptr;
	}

	void OnBarSize(wxSizeEvent &e) {
		e.Skip();
		if (state().phase != Phase::Hidden) CallAfter([this] { Place(); });
	}
	void Sync() { Place(); }

	/// O teclado continua com o Aegisub: o botão nunca pega o foco.
	bool AcceptsFocus() const override { return false; }
};

void Check() {
	State &s = state();
	if (s.checking || (s.phase != Phase::Hidden && s.phase != Phase::Available)) return;
	s.checking = true;
	RunCompanion(L"--update-check" + Lang(), [](Message const& m) {
		State &s = state();
		// sem internet ou com erro, fica como estava: o botão só fala de versão nova
		if (!m.error.empty()) { LOG_D("tensho/update") << m.error; return; }
		if (s.phase != Phase::Hidden && s.phase != Phase::Available) return;
		s.found = m;
		s.phase = m.kind == Kind::None ? Phase::Hidden : Phase::Available;
		if (s.button) s.button->Sync();
	}, [] { state().checking = false; });
}

class CheckTimer final : public wxTimer {
	void Notify() override {
		Check();
		StartOnce(kRecheckMs);
	}
};

}

void Attach(wxToolBar *toolbar, agi::Context *context) {
	new UpdateButton(toolbar, context);
	static CheckTimer *timer = nullptr;   // vive até o fim do processo
	if (!timer) {
		timer = new CheckTimer;
		timer->StartOnce(kFirstCheckMs);
	}
}

}
