// Tensho Edition: modo da interface (ver ui_mode.h).

#include "ui_mode.h"
#include "ui_mode_core.h"

#include "options.h"
#include "preferences.h"
#include "preferences_base.h"

#include <libaegisub/exception.h>
#include <libaegisub/option.h>

#include <wx/choice.h>
#include <wx/intl.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace tensho::mode {

bool Focus() {
	try { return IsFocusValue(OPT_GET("Tensho/UI Mode")->GetString()); }
	catch (agi::Exception const&) { return true; }
}

bool HidesMenuCommand(std::string_view command) { return Focus() && FocusHidesMenuCommand(command); }
bool HidesGridContextCommand(std::string_view command) { return Focus() && FocusHidesGridContextCommand(command); }
bool HidesSubmenu(std::string_view submenu) { return Focus() && FocusHidesSubmenu(submenu); }
bool HidesToolbarButton(std::string_view command) {
	// o botão das dimensões do vídeo só existe no Foco (no Clássico o zoom fica na barra de baixo do vídeo)
	if (command == "tensho/video/dimensions") return !Focus();
	return Focus() && FocusHidesToolbarButton(command);
}

void AddPreferencesRow(OptionPage *page, PageSection section) {
	auto *choice = new wxChoice(section.box, wxID_ANY);
	choice->Append(_("Focus (essentials for YouTube subtitles)"));
	choice->Append(_("Classic (everything, like Aegisub)"));
	choice->SetSelection(Focus() ? 0 : 1);

	section.sizer->Add(new wxStaticText(section.box, wxID_ANY, _("Interface mode")), 1, wxALIGN_CENTRE_VERTICAL);
	section.sizer->Add(choice, wxSizerFlags().Expand());

	Preferences *prefs = page->parent;
	choice->Bind(wxEVT_CHOICE, [=](wxCommandEvent &) {
		bool focus = choice->GetSelection() == 0;
		prefs->AddPendingChange([=] { OPT_SET("Tensho/UI Mode")->SetString(focus ? "foco" : "classico"); });
	});
}

}
