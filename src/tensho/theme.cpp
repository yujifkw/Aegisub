// Tensho Edition: aplicação dos temas (ver theme.h). A leitura do JSON e a escolha do tema "sistema" estão
// em theme_core.h (testadas em tests/tests/tensho_theme.cpp).

#include "theme.h"
#include "theme_core.h"

#include "options.h"
#include "preferences.h"
#include "preferences_base.h"

#include <libaegisub/color.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>

#include <wx/app.h>
#include <wx/choice.h>
#include <wx/frame.h>
#include <wx/intl.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace tensho::theme {

namespace {

struct State {
	Theme current;
	Palette pal;
	bool have_current = false;
	bool startup_dark = false;
	bool startup_known = false;
	int next_listener = 1;
	std::map<int, std::function<void()>> listeners;
};

State &state() {
	static State s;
	return s;
}

wxColour ToWx(Rgba c) { return wxColour(static_cast<unsigned char>(c.r), static_cast<unsigned char>(c.g), static_cast<unsigned char>(c.b)); }

Palette MakePalette(UiColors const& ui) {
	Palette p;
	p.window = ToWx(ui.window);
	p.surface = ToWx(ui.surface);
	p.surface2 = ToWx(ui.surface2);
	p.text = ToWx(ui.text);
	p.text2 = ToWx(ui.text2);
	p.border_solid = ToWx(Blend(ui.border, ui.window));
	p.accent = ToWx(ui.accent);
	Rgba dim = ui.accent;
	dim.a = 0.25;
	p.accent_dim = ToWx(Blend(dim, ui.surface));
	return p;
}

/// O Windows está no modo claro para aplicativos? (registro AppsUseLightTheme; sem a chave, claro)
bool AppsUseLight() {
#ifdef _WIN32
	DWORD v = 1, size = sizeof(v);
	if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
	                 RRF_RT_REG_DWORD, nullptr, &v, &size) == ERROR_SUCCESS)
		return v != 0;
#endif
	return true;
}

std::string ReadFile(std::filesystem::path const& p) {
	std::ifstream in(p, std::ios::binary);
	std::ostringstream ss;
	ss << in.rdbuf();
	return ss.str();
}

/// Todos os temas: ?data primeiro, ?user por cima.
std::map<std::string, Theme> LoadAll() {
	std::map<std::string, Theme> all;
	for (const char *dir : {"?data/tensho/themes", "?user/tensho/themes"}) {
		std::error_code ec;
		std::filesystem::path d = config::path->Decode(dir);
		for (auto const& entry : std::filesystem::directory_iterator(d, ec)) {
			if (ec) break;
			if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
			Theme t;
			std::string err;
			std::string id = entry.path().stem().string();
			if (!ParseTheme(ReadFile(entry.path()), t, err)) {
				LOG_E("tensho/theme") << "tema " << id << ": " << err;
				continue;
			}
			t.id = id;
			if (t.name.empty()) t.name = id;
			all[id] = std::move(t);
		}
	}
	return all;
}

/// Tema pelo id. Sem o arquivo (ex.: execução fora do pacote) os três temas do Edition têm um substituto
/// só com a paleta, sem as cores do Aegisub.
Theme Find(std::map<std::string, Theme> const& all, std::string const& id) {
	if (auto it = all.find(id); it != all.end()) return it->second;
	Theme t;
	t.id = id;
	t.dark = id == "tensho-escuro";
	t.name = id;
	t.ui = DefaultUi(t.dark);
	return t;
}

std::string OptionTheme() {
	try { return OPT_GET("Tensho/Theme")->GetString(); }
	catch (agi::Exception const&) { return "sistema"; }
}


void Notify() {
	auto copy = state().listeners;
	for (auto &[id, fn] : copy) fn();
}

/// Aplica `t`: grava as cores se `write_colours`, ajusta o modo escuro e guarda a paleta.
void Install(std::map<std::string, Theme> const& all, Theme const& t, bool write_colours) {
	State &s = state();
	// o estado novo vale antes de gravar as cores: quem ouve as opções (a grade) já pergunta Modern() com o tema certo
	s.current = t;
	s.pal = MakePalette(t.ui);
	s.have_current = true;
	if (write_colours) {
		std::set<std::string> keys;
		for (auto const& [id, th] : all) for (auto const& kv : th.colour) keys.insert(kv.first);
		for (auto const& kv : t.colour) keys.insert(kv.first);
		for (auto const& err : ApplyColours(*config::opt, t, std::vector<std::string>(keys.begin(), keys.end())))
			LOG_E("tensho/theme") << err;
		try { OPT_SET("Tensho/Theme Applied")->SetString(t.id); } catch (agi::Exception const&) {}
	}
	try { OPT_SET("App/Dark Mode")->SetBool(t.dark); } catch (agi::Exception const&) {}
}

}

Palette const& Ui() {
	State &s = state();
	if (!s.have_current) { static Palette classic = MakePalette(DefaultUi(false)); return classic; }
	return s.pal;
}

bool IsDark() { return state().have_current && state().current.dark; }

bool Modern() { return state().have_current && state().current.id != "classico"; }

std::vector<Info> List() {
	std::vector<Info> out;
	for (auto const& [id, t] : LoadAll()) out.push_back({id, t.name, t.dark});
	std::sort(out.begin(), out.end(), [](Info const& a, Info const& b) { return a.name < b.name; });
	return out;
}

std::string ResolvedId() {
	auto all = LoadAll();
	std::string id = ResolveThemeId(OptionTheme(), AppsUseLight());
	if (all.count(id) || id == "tensho-escuro" || id == "tensho-claro" || id == "classico") return id;
	return ResolveThemeId("sistema", AppsUseLight());   // arquivo sumiu: segue o Windows
}

void ApplyInitial() {
	State &s = state();
	auto all = LoadAll();
	std::string id = ResolvedId();
	Theme t = Find(all, id);
	std::string applied;
	try { applied = OPT_GET("Tensho/Theme Applied")->GetString(); } catch (agi::Exception const&) {}
	// só repinta as cores quando o tema mudou: depois disso elas são do usuário (preset ajustável nas Preferências)
	Install(all, t, applied != id);
	s.startup_dark = t.dark;
	s.startup_known = true;
}

bool ApplyCurrent() {
	State &s = state();
	auto all = LoadAll();
	std::string id = ResolvedId();
	Theme t = Find(all, id);
	std::string applied;
	try { applied = OPT_GET("Tensho/Theme Applied")->GetString(); } catch (agi::Exception const&) {}
	Install(all, t, applied != id);
	Notify();
	return s.startup_known && s.startup_dark != t.dark;
}

void OfferRestart(wxWindow *parent) {
#ifdef _WIN32
	wxMessageDialog dlg(parent, _("The light/dark mode of the native controls only changes when Aegisub restarts. Restart now?"),
	                    _("Theme"), wxYES_NO | wxICON_QUESTION);
	dlg.SetYesNoLabels(_("Restart now"), _("Later"));
	if (dlg.ShowModal() != wxID_YES) return;
	wxWindow *top = wxTheApp->GetTopWindow();
	if (!top || !top->Close()) return;   // o usuário cancelou ao ser perguntado sobre salvar
	std::wstring exe = wxStandardPaths::Get().GetExecutablePath().ToStdWstring();
	// o novo processo só sobe depois de uns segundos, para o atual terminar de gravar as opções
	std::wstring cmd = L"cmd.exe /c \"ping -n 3 127.0.0.1 >nul & start \"\" \"" + exe + L"\"\"";
	STARTUPINFOW si{};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi{};
	if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
	}
#else
	(void)parent;
#endif
}

int AddListener(std::function<void()> fn) {
	State &s = state();
	int id = s.next_listener++;
	s.listeners[id] = std::move(fn);
	return id;
}

void RemoveListener(int id) { state().listeners.erase(id); }

std::string UiJson() {
	UiColors const& u = (state().have_current ? state().current.ui : DefaultUi(false));
	auto q = [](Rgba c) { return "\"" + ToCss(c) + "\""; };
	return "{\"window\":" + q(u.window) + ",\"surface\":" + q(u.surface) + ",\"surface2\":" + q(u.surface2) +
	       ",\"text\":" + q(u.text) + ",\"text2\":" + q(u.text2) + ",\"border\":" + q(u.border) + ",\"accent\":" + q(u.accent) +
	       ",\"dark\":" + (IsDark() ? "true" : "false") + "}";
}

void AddPreferencesRow(OptionPage *page, PageSection section) {
	auto themes = List();
	auto *choice = new wxChoice(section.box, wxID_ANY);
	auto ids = std::make_shared<std::vector<std::string>>();
	choice->Append(_("Follow Windows"));
	ids->push_back("sistema");
	for (auto const& t : themes) {
		choice->Append(wxString::FromUTF8(t.name));
		ids->push_back(t.id);
	}
	std::string cur = OptionTheme();
	int sel = 0;
	for (size_t i = 0; i < ids->size(); ++i) if ((*ids)[i] == cur) sel = static_cast<int>(i);
	choice->SetSelection(sel);

	section.sizer->Add(new wxStaticText(section.box, wxID_ANY, _("Theme")), 1, wxALIGN_CENTRE_VERTICAL);
	section.sizer->Add(choice, wxSizerFlags().Expand());

	Preferences *prefs = page->parent;
	auto queued = std::make_shared<bool>(false);
	choice->Bind(wxEVT_CHOICE, [=](wxCommandEvent &) {
		if (*queued) return;
		*queued = true;
		prefs->AddPendingChange([=] {
			*queued = false;
			int i = choice->GetSelection();
			if (i < 0 || i >= static_cast<int>(ids->size())) return;
			OPT_SET("Tensho/Theme")->SetString((*ids)[i]);
			if (ApplyCurrent()) OfferRestart(prefs);
		});
	});
}

}
