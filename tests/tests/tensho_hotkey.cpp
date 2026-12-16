// Tensho Edition: testes da migração de atalhos `tensho-3` (src/tensho/hotkey_core.h).

#include "../../src/tensho/hotkey_core.h"

#include <main.h>

#include <libaegisub/hotkey.h>

using namespace tensho::hotkey_migrate;

namespace {
// O trecho do hotkey.json padrão do fork que causava o bug: Enter na grade alternava as pastas.
const char kOldPreset[] = R"raw({
	"Audio" : {
		"audio/commit" : ["Enter", "G"]
	},
	"Subtitle Grid" : {
		"subtitle/select/all" : ["Ctrl-A"],
		"grid/fold/toggle" : ["Enter"]
	},
	"Subtitle Edit Box" : {
		"grid/line/next/create" : ["Enter", "KP_Enter"]
	}
})raw";

std::string KeysOf(agi::hotkey::Hotkey::HotkeyMap const& m, std::string_view cmd, std::string_view ctx) {
	std::string out;
	auto range = m.equal_range(cmd);
	for (auto it = range.first; it != range.second; ++it)
		if (it->second.Context() == ctx) out += (out.empty() ? "" : ",") + std::string(it->second.Str());
	return out;
}
}

TEST(tensho_hotkey, grid_enter_goes_to_audio_commit_after_migration) {
	agi::hotkey::Hotkey h("", kOldPreset);
	// antes: o Enter na grade era do fold/toggle
	EXPECT_EQ(h.Scan("Subtitle Grid", "Enter", false), "grid/fold/toggle");

	auto map = h.GetHotkeyMap();
	EXPECT_EQ(MigrateGridEnter(map), 1);

	// depois: a grade não tem mais Enter (o Enter cai no contexto "Audio", audio/commit, como no Aegisub original)
	EXPECT_EQ(KeysOf(map, "grid/fold/toggle", "Subtitle Grid"), "Ctrl-Enter");
	for (auto const& [name, combo] : map)
		if (combo.Context() == "Subtitle Grid") EXPECT_NE(combo.Str(), "Enter") << name;
	EXPECT_EQ(h.Scan("Audio", "Enter", false), "audio/commit");
}

TEST(tensho_hotkey, only_the_exact_pair_is_changed) {
	agi::hotkey::Hotkey h("", kOldPreset);
	auto map = h.GetHotkeyMap();
	MigrateGridEnter(map);
	EXPECT_EQ(KeysOf(map, "audio/commit", "Audio"), "Enter,G");
	EXPECT_EQ(KeysOf(map, "grid/line/next/create", "Subtitle Edit Box"), "Enter,KP_Enter");
	EXPECT_EQ(KeysOf(map, "subtitle/select/all", "Subtitle Grid"), "Ctrl-A");
	EXPECT_EQ(KeysOf(map, "grid/fold/toggle", "Subtitle Grid"), "Ctrl-Enter");
	EXPECT_EQ(map.size(), 6u);
	// segunda passada: nada a fazer
	EXPECT_EQ(MigrateGridEnter(map), 0);
}

TEST(tensho_hotkey, user_customization_is_kept) {
	static const char custom[] = R"raw({
		"Subtitle Grid" : { "grid/fold/toggle" : ["F2"] },
		"Default" : { "grid/fold/toggle" : ["Enter"] }
	})raw";
	agi::hotkey::Hotkey h("", custom);
	auto map = h.GetHotkeyMap();
	EXPECT_EQ(MigrateGridEnter(map), 0);   // F2 é escolha do usuário; Enter em outro contexto também não é o par
	EXPECT_EQ(KeysOf(map, "grid/fold/toggle", "Subtitle Grid"), "F2");
	EXPECT_EQ(KeysOf(map, "grid/fold/toggle", "Default"), "Enter");
}

TEST(tensho_hotkey, busy_new_combo_only_removes_the_old_one) {
	static const char busy[] = R"raw({
		"Subtitle Grid" : {
			"grid/fold/toggle" : ["Enter"],
			"grid/fold/open_all" : ["Ctrl-Enter"]
		}
	})raw";
	agi::hotkey::Hotkey h("", busy);
	auto map = h.GetHotkeyMap();
	EXPECT_EQ(MigrateGridEnter(map), 1);
	EXPECT_EQ(map.count("grid/fold/toggle"), 0u);
	EXPECT_EQ(KeysOf(map, "grid/fold/open_all", "Subtitle Grid"), "Ctrl-Enter");
}
