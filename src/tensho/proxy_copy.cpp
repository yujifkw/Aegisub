// Tensho Edition: "Criar cópia em 1080p..." (ver proxy_copy.h).

#include "proxy_copy.h"

#include "preview_panel.h"
#include "preview_service.h"
#include "proxy_core.h"
#include "theme.h"

#include "ass_file.h"
#include "async_video_provider.h"
#include "frame_main.h"
#include "include/aegisub/context.h"
#include "project.h"
#include "video_controller.h"

#include <libaegisub/fs.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>

#include <wx/app.h>
#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/gauge.h>
#include <wx/intl.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/stockitem.h>
#include <wx/timer.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>

namespace tensho::proxycopy {

namespace {

constexpr int kCancelWaitMs = 6000;

void Diag(std::string const& text) {
	char buf[1024];
	DWORD n = GetEnvironmentVariableA("TENSHO_PREVIEW_DIAG", buf, sizeof(buf));
	if (n == 0 || n >= sizeof(buf)) return;
	std::ofstream out(std::filesystem::path(std::string(buf, n)), std::ios::app | std::ios::binary);
	out << "proxy: " << text << "\n";
}

wxString Utf8(std::string const& s) { return wxString::FromUTF8(s); }

/// Caminhos viajam como UTF-8 (JSON do serviço); path::string() no Windows seria a página de código ANSI.
std::string U8(std::filesystem::path const& p) { auto s = p.u8string(); return std::string(s.begin(), s.end()); }
agi::fs::path FromU8(std::string const& s) { return agi::fs::path(std::filesystem::path(std::u8string(s.begin(), s.end()))); }
wxString NameOf(std::string const& u8path) { return Utf8(U8(FromU8(u8path).filename())); }

class CopyDialog;
CopyDialog *g_active = nullptr;

/// Progresso da geração: barra e Cancelar. Modal; fecha sozinha quando o serviço responde.
class CopyDialog final : public wxDialog {
public:
	enum class Result { Pending, Done, Cancelled, NotNeeded, Failed };
	Result result = Result::Pending;
	std::string path;     ///< cópia pronta
	std::string error;
	std::string codec;
	int source_height = 0;

	CopyDialog(wxWindow *parent, std::string const& original, int height)
	: wxDialog(parent, wxID_ANY, _("Create 1080p copy"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE)
	, original(original)
	, source_height(height)
	, cancel_timer(this)
	{
		SetBackgroundColour(theme::Ui().window);
		auto *sizer = new wxBoxSizer(wxVERTICAL);
		name_label = new wxStaticText(this, wxID_ANY, NameOf(original), wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_MIDDLE);
		name_label->SetForegroundColour(theme::Ui().text);
		status = new wxStaticText(this, wxID_ANY, _("Analyzing the video..."));
		status->SetForegroundColour(theme::Ui().text2);
		gauge = new wxGauge(this, wxID_ANY, 1000, wxDefaultPosition, FromDIP(wxSize(420, 14)), wxGA_HORIZONTAL | wxGA_SMOOTH);
		cancel = new wxButton(this, wxID_CANCEL, wxStripMenuCodes(wxGetStockLabel(wxID_CANCEL, wxSTOCK_WITHOUT_ELLIPSIS)));
		sizer->Add(name_label, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(18));
		sizer->Add(status, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(6));
		sizer->Add(gauge, 0, wxEXPAND | wxALL, FromDIP(18));
		sizer->Add(cancel, 0, wxALIGN_RIGHT | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(18));
		SetSizerAndFit(sizer);
		CentreOnParent();
		cancel->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { RequestCancel(); });
		Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent &) { RequestCancel(); });
		Bind(wxEVT_TIMER, [this](wxTimerEvent &) { Finish(Result::Cancelled); });
		Bind(wxEVT_SHOW, [this](wxShowEvent &e) {
			e.Skip();
			if (e.IsShown() && !started) { started = true; CallAfter([this] { Begin(); }); }
		});
	}

	~CopyDialog() override {
		if (g_active == this) g_active = nullptr;
	}

	void RequestCancel() {
		if (result != Result::Pending) return;
		if (cancelling) { Finish(Result::Cancelled); return; }
		cancelling = true;
		status->SetLabel(_("Cancelling..."));
		cancel->Enable(false);
		Diag("cancelar pedido");
		if (service && proxy_id) service->CancelProxy(proxy_id);
		else Finish(Result::Cancelled);   // ainda analisando: nada a matar
		cancel_timer.Start(kCancelWaitMs, wxTIMER_ONE_SHOT);
	}

private:
	std::string original;
	wxTimer cancel_timer;
	wxStaticText *name_label = nullptr, *status = nullptr;
	wxGauge *gauge = nullptr;
	wxButton *cancel = nullptr;
	std::unique_ptr<PreviewService> service;
	uint64_t proxy_id = 0;
	bool started = false, cancelling = false;
	std::shared_ptr<bool> alive = std::make_shared<bool>(true);

	void Finish(Result r) {
		if (result != Result::Pending) return;
		result = r;
		cancel_timer.Stop();
		*alive = false;
		Diag("fim resultado=" + std::to_string(static_cast<int>(r)) + " path=" + path + " erro=" + error);
		CallAfter([this] { if (IsModal()) EndModal(wxID_OK); });
	}

	void Begin() {
		service = std::make_unique<PreviewService>([]() -> agi::fs::path { return agi::fs::path(CompanionExePath()); });
		if (NeedsProbe(source_height)) {
			auto flag = alive;
			service->Probe(original, [this, flag](PreviewService::ProbeResult const& r) {
				if (!*flag || result != Result::Pending || cancelling) return;
				if (r.ok) codec = r.codec;
				Diag("probe codec=" + r.codec + " " + std::to_string(r.width) + "x" + std::to_string(r.height) + (r.ok ? "" : " erro=" + r.error));
				// sem codec (probe falhou) o vídeo ainda pode ser copiado: o usuário pediu
				if (r.ok && Decide(source_height, r.codec) == Verdict::NotNeeded) Finish(Result::NotNeeded);
				else StartCopy();
			});
		}
		else StartCopy();
	}

	static bool NeedsProbe(int h) { return proxycopy::NeedsProbe(h); }
	static Verdict Decide(int h, std::string const& c) { return proxycopy::Decide(h, c); }

	void StartCopy() {
		status->SetLabel(_("Encoding the copy..."));
		auto flag = alive;
		proxy_id = service->Proxy(original, [this, flag](PreviewService::ProxyResult const& r) {
			if (!*flag || result != Result::Pending) return;
			if (!r.done) {
				if (cancelling) return;
				gauge->SetValue(static_cast<int>(r.progress * 1000));
				status->SetLabel(wxString::Format(_("Encoding the copy... %d%%"), static_cast<int>(r.progress * 100)));
				return;
			}
			if (r.cancelled) Finish(Result::Cancelled);
			else if (r.ok) { path = r.path; gauge->SetValue(1000); Finish(Result::Done); }
			else if (cancelling) Finish(Result::Cancelled);
			else { error = r.error; Finish(Result::Failed); }
		}, kTargetHeight);
		Diag("copia pedida id=" + std::to_string(proxy_id));
	}
};

void LoadAt(agi::Context *c, std::string const& file, int frame) {
	c->project->LoadVideo(FromU8(file));
	if (c->project->VideoProvider() && c->project->VideoName() == FromU8(file)) {
		int last = c->project->VideoProvider()->GetFrameCount() - 1;
		c->videoController->JumpToFrame(std::max(0, std::min(frame, last)));
	}
}

}

bool CanCreate(agi::Context const *c) {
	if (!c->project->VideoProvider()) return false;
	return !c->project->VideoName().empty() && !agi::Path::IsDummyPath(c->project->VideoName());
}

bool CanRevert(agi::Context const *c) {
	if (!c->project->VideoProvider()) return false;
	std::string orig = c->ass->Properties.tensho_video_original;
	if (orig.empty()) return false;
	std::error_code ec;
	return LooksLikeCopy(U8(c->project->VideoName())) && std::filesystem::exists(FromU8(orig), ec);
}

void Create(agi::Context *c) {
	if (g_active || !CanCreate(c)) return;
	std::string original = U8(c->project->VideoName());
	int height = c->project->VideoProvider()->GetHeight();
	int frame = c->videoController->GetFrameN();
	c->videoController->Stop();
	Diag("inicio original=" + original + " altura=" + std::to_string(height) + " quadro=" + std::to_string(frame));

	CopyDialog dlg(c->parent, original, height);
	g_active = &dlg;
	dlg.ShowModal();
	g_active = nullptr;

	switch (dlg.result) {
	case CopyDialog::Result::NotNeeded:
		wxMessageBox(_("This video is already 1080p or smaller and uses a light codec (H.264), so a copy is not needed."),
		             _("Create 1080p copy"), wxOK | wxICON_INFORMATION, c->parent);
		break;
	case CopyDialog::Result::Failed:
		wxMessageBox(_("Could not create the 1080p copy:") + "\n\n" + Utf8(dlg.error), _("Create 1080p copy"), wxOK | wxICON_ERROR, c->parent);
		break;
	case CopyDialog::Result::Done: {
		std::string copy = dlg.path;
		// o diálogo precisa sumir antes de carregar o vídeo (o Aegisub abre o seu próprio progresso)
		LoadAt(c, copy, frame);
		if (c->project->VideoProvider() && c->project->VideoName() == FromU8(copy)) {
			c->ass->Properties.tensho_video_original = original;
			c->frame->StatusTimeout(wxString::Format(_("Using 1080p copy of %s"), NameOf(original)), 30000);
			Diag("copia aberta: " + copy + " quadro=" + std::to_string(c->videoController->GetFrameN()));
		}
		break;
	}
	default: break;
	}
}

void Revert(agi::Context *c) {
	if (!CanRevert(c)) return;
	std::string orig = c->ass->Properties.tensho_video_original;
	int frame = c->videoController->GetFrameN();
	c->videoController->Stop();
	LoadAt(c, orig, frame);
	if (c->project->VideoProvider() && c->project->VideoName() == FromU8(orig)) {
		c->ass->Properties.tensho_video_original.clear();
		c->frame->StatusTimeout(wxString::Format(_("Back to the original video: %s"), NameOf(orig)), 20000);
		Diag("voltou ao original: " + orig);
	}
}

bool TestCommand(agi::Context *c, std::string const& line) {
	if (line.rfind("proxy ", 0) != 0) return false;
	std::string rest = line.substr(6);
	if (rest == "start") wxTheApp->CallAfter([c] { Create(c); });
	else if (rest == "cancel") { if (g_active) g_active->RequestCancel(); else Diag("cancel sem copia ativa"); }
	else if (rest == "revert") wxTheApp->CallAfter([c] { Revert(c); });
	else if (rest == "snap") {
		Diag(std::string("snap video=") + U8(c->project->VideoName()) + " original=" + c->ass->Properties.tensho_video_original +
		     " quadro=" + std::to_string(c->videoController->GetFrameN()) +
		     " altura=" + std::to_string(c->project->VideoProvider() ? c->project->VideoProvider()->GetHeight() : 0) +
		     " dialogo=" + (g_active ? "1" : "0"));
	}
	return true;
}

}
