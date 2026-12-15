// Tensho Edition: testes das listas do modo Foco (src/tensho/ui_mode_core.h).

#include "../../src/tensho/ui_mode_core.h"

#include <main.h>
#include <util.h>

using namespace tensho;

TEST(tensho_mode, focus_keeps_the_essentials) {
	for (const char *c : {"subtitle/open", "subtitle/save", "video/play", "audio/play/selection", "audio/commit", "time/shift",
	                      "tool/translation_assistant", "edit/undo", "app/exit", "audio/karaoke"}) {
		EXPECT_FALSE(mode::FocusHidesToolbarButton(c)) << c;
		EXPECT_FALSE(mode::FocusHidesMenuCommand(c)) << c;
	}
}

TEST(tensho_mode, focus_hides_the_rare) {
	EXPECT_TRUE(mode::FocusHidesToolbarButton("audio/play/to_end"));
	EXPECT_TRUE(mode::FocusHidesToolbarButton("video/tool/perspective"));
	EXPECT_TRUE(mode::FocusHidesMenuCommand("tool/export"));
	EXPECT_TRUE(mode::FocusHidesSubmenu("main/video/override ar"));
	EXPECT_FALSE(mode::FocusHidesSubmenu("main/subtitle/insert lines"));
}

TEST(tensho_mode, option_value) {
	EXPECT_TRUE(mode::IsFocusValue("foco"));
	EXPECT_TRUE(mode::IsFocusValue(""));
	EXPECT_FALSE(mode::IsFocusValue("classico"));
}
