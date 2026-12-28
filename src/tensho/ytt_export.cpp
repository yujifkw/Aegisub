// Tensho Edition: "Exportar YTT (YTSubConverter)..." (ver ytt_export.h).

#include "ytt_export.h"
#include "ytt_export_core.h"

#include "preview_panel.h"
#include "theme.h"

#include "command/command.h"
#include "compat.h"
#include "include/aegisub/context.h"
#include "options.h"
#include "subs_controller.h"

#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>

#include <wx/app.h>
#include <wx/intl.h>
#include <wx/msgdlg.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <string>
#include <thread>

namespace tensho::yttexport {

namespace {
std::atomic_bool running{false};

bool Portuguese() {
	try { return OPT_GET("App/Language")->GetString().rfind("pt", 0) == 0; }
	catch (agi::Exception const&) { return false; }
}

std::wstring Wide(std::string const& u8) {
	if (u8.empty()) return {};
	int n = MultiByteToWideChar(CP_UTF8, 0, u8.data(), (int)u8.size(), nullptr, 0);
	std::wstring w(n, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, u8.data(), (int)u8.size(), w.data(), n);
	return w;
}

/// Roda o companion (a janela de opções vive no processo dele) e devolve o que ele escreveu no stdout.
std::string RunCompanion(std::filesystem::path const& exe, std::wstring const& args, std::string &err) {
	SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
	HANDLE out_r = nullptr, out_w = nullptr;
	if (!CreatePipe(&out_r, &out_w, &sa, 0)) { err = "CreatePipe failed"; return {}; }
	SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);

	STARTUPINFOW si{};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdOutput = out_w;
	si.hStdError = out_w;
	si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
	PROCESS_INFORMATION pi{};
	std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
	BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
	CloseHandle(out_w);
	if (!ok) {
		CloseHandle(out_r);
		err = "could not start " + exe.string();
		return {};
	}
	std::string text;
	char buf[4096];
	DWORD got = 0;
	while (ReadFile(out_r, buf, sizeof(buf), &got, nullptr) && got > 0) text.append(buf, got);
	WaitForSingleObject(pi.hProcess, INFINITE);
	CloseHandle(pi.hProcess);
	CloseHandle(pi.hThread);
	CloseHandle(out_r);
	return text;
}

void OpenFolder(std::wstring const& file) {
	std::wstring args = L"/select,\"" + file + L"\"";
	ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

void ShowResult(agi::Context *c, Reply const& r) {
	if (r.cancelled) return;
	if (!r.ok) {
		wxMessageBox(_("Could not export the YTT:") + "\n" + wxString::FromUTF8(r.error), _("Export YTT (YTSubConverter)"),
			wxOK | wxICON_ERROR, c->parent);
		return;
	}
	wxMessageDialog dlg(c->parent, _("YTT saved to:") + "\n" + wxString::FromUTF8(r.path), _("Export YTT (YTSubConverter)"),
		wxYES_NO | wxICON_INFORMATION);
	dlg.SetYesNoLabels(_("Open folder"), _("Close"));
	if (dlg.ShowModal() == wxID_YES) OpenFolder(Wide(r.path));
}

/// O .ass aberto, se ele já existe em disco; vazio se não.
std::filesystem::path AssOnDisk(agi::Context *c) {
	auto &subs = *c->subsController;
	std::filesystem::path ass = subs.CanSave() ? std::filesystem::path(subs.Filename()) : std::filesystem::path();
	auto ext = ass.extension().wstring();
	std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
	return ext == L".ass" ? ass : std::filesystem::path();
}
}

void OpenYouTube(agi::Context *c) {
	// a janela lê o arquivo do disco: grava antes o que está na memória (sem .ass salvo, ela abre só para gerenciar)
	std::filesystem::path ass = AssOnDisk(c);
	if (!ass.empty() && c->subsController->IsModified()) {
		try { c->subsController->Save(c->subsController->Filename()); }
		catch (agi::Exception const& e) {
			wxMessageBox(to_wx(e.GetMessage()), _("Error"), wxOK | wxICON_ERROR, c->parent);
			return;
		}
	}
	std::filesystem::path exe = CompanionExePath();
	std::wstring cmd = L"\"" + exe.wstring() + L"\" " + YouTubeArguments(ass.wstring(), Portuguese(), theme::IsDark());
	STARTUPINFOW si{};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi{};
	if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
		wxMessageBox(_("Could not open the YouTube subtitles window:") + "\n" + wxString(exe.wstring()), _("Error"), wxOK | wxICON_ERROR, c->parent);
		return;
	}
	AllowSetForegroundWindow(ASFW_ANY);   // a janela já aberta (outro processo) também pode vir para a frente
	CloseHandle(pi.hProcess);
	CloseHandle(pi.hThread);
}

bool CanExport(agi::Context const *) { return !running.load(); }

void Export(agi::Context *c) {
	if (running.load()) return;

	// o .ytt sai ao lado do .ass: o arquivo precisa existir em disco, salvo com o que está na memória
	auto &subs = *c->subsController;
	std::filesystem::path ass = subs.CanSave() ? std::filesystem::path(subs.Filename()) : std::filesystem::path();
	auto ext = ass.extension().wstring();
	std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
	if (ass.empty() || ext != L".ass") {
		if (wxMessageBox(_("The subtitles need to be saved as an .ass file first, because the .ytt is created next to it. Save now?"),
				_("Export YTT (YTSubConverter)"), wxYES_NO | wxICON_QUESTION, c->parent) != wxYES)
			return;
		cmd::call("subtitle/save/as", c);
		ass = subs.CanSave() ? std::filesystem::path(subs.Filename()) : std::filesystem::path();
		ext = ass.extension().wstring();
		std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
		if (ass.empty() || ext != L".ass" || subs.IsModified()) return;   // cancelou o Salvar como
	}
	else if (subs.IsModified()) {
		try { subs.Save(subs.Filename()); }
		catch (agi::Exception const& e) {
			wxMessageBox(to_wx(e.GetMessage()), _("Error"), wxOK | wxICON_ERROR, c->parent);
			return;
		}
	}

	std::filesystem::path exe = CompanionExePath();
	std::wstring args = Arguments(ass.wstring(), Portuguese(), theme::IsDark());
	running = true;
	std::thread([c, exe, args] {
		std::string err;
		std::string out = RunCompanion(exe, args, err);
		Reply r = out.empty() ? Reply{} : ParseReply(out);
		if (out.empty()) r.error = err.empty() ? "no answer from the export window" : err;
		running = false;
		if (wxTheApp) wxTheApp->CallAfter([c, r] { ShowResult(c, r); });
	}).detach();
}

}
