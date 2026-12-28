// Tensho Edition: testes das listas do modo Foco (src/tensho/ui_mode_core.h).

#include "../../src/tensho/ui_mode_core.h"

#include <main.h>
#include <util.h>

using namespace tensho;

TEST(tensho_mode, focus_keeps_the_essentials) {
	for (const char *c : {"subtitle/open", "subtitle/save", "video/play", "audio/play/selection", "audio/commit", "time/shift",
	                      "tool/translation_assistant", "edit/undo", "app/exit", "audio/karaoke", "video/open/dummy"}) {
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

// ---- 2.14: menu de contexto da grade no Foco ----

TEST(tensho_mode, grid_context_focus_hides_join_and_audio_clip_only_there) {
	for (const char *c : {"edit/line/join/concatenate", "edit/line/join/keep_first", "edit/line/join/as_karaoke", "audio/save/clip"}) {
		EXPECT_TRUE(mode::FocusHidesGridContextCommand(c)) << c;
		// o menu principal e os atalhos continuam com os comandos: a lista geral do Foco não os esconde
		EXPECT_FALSE(mode::FocusHidesMenuCommand(c)) << c;
	}
	for (const char *c : {"subtitle/insert/before", "edit/line/duplicate", "edit/line/split/before", "time/continuous/start",
	                      "edit/line/cut", "edit/line/delete", "tensho/ytt/export", "grid/fold/toggle"})
		EXPECT_FALSE(mode::FocusHidesGridContextCommand(c)) << c;
}

TEST(tensho_mode, separator_cleanup) {
	using V = std::vector<bool>;
	// grupo do meio some: sobram dois separadores seguidos
	EXPECT_EQ(mode::KeepAfterSeparatorCleanup(V{0, 1, 0, 1, 1, 0}), (V{1, 1, 1, 1, 0, 1}));
	// começo e fim
	EXPECT_EQ(mode::KeepAfterSeparatorCleanup(V{1, 0, 1}), (V{0, 1, 0}));
	EXPECT_EQ(mode::KeepAfterSeparatorCleanup(V{1, 1, 0, 1, 1}), (V{0, 0, 1, 0, 0}));
	// já limpo: nada muda; vazio e só separadores
	EXPECT_EQ(mode::KeepAfterSeparatorCleanup(V{0, 1, 0}), (V{1, 1, 1}));
	EXPECT_EQ(mode::KeepAfterSeparatorCleanup(V{}), V{});
	EXPECT_EQ(mode::KeepAfterSeparatorCleanup(V{1, 1}), (V{0, 0}));
}
