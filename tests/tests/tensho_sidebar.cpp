// Tensho Edition: testes da parte pura do painel lateral (src/tensho/sidebar_core.h).

#include "../../src/tensho/sidebar_core.h"

#include <main.h>

#include <libaegisub/hotkey.h>

using namespace tensho::sidebar;

TEST(tensho_sidebar, license_key_format) {
	EXPECT_TRUE(IsValidKey("TS-ABCD-1234-WXYZ-0987"));
	EXPECT_TRUE(IsValidKey("TS-TEST-TEST-TEST-TEST"));
	EXPECT_FALSE(IsValidKey(""));
	EXPECT_FALSE(IsValidKey("TS-ABCD-1234-WXYZ-098"));        // curta
	EXPECT_FALSE(IsValidKey("TS-ABCD-1234-WXYZ-09876"));      // longa
	EXPECT_FALSE(IsValidKey("ts-ABCD-1234-WXYZ-0987"));       // prefixo em minúsculas
	EXPECT_FALSE(IsValidKey("TS-abcd-1234-WXYZ-0987"));       // minúsculas
	EXPECT_FALSE(IsValidKey("TS-ABCD_1234-WXYZ-0987"));       // separador errado
	EXPECT_FALSE(IsValidKey("TS-ABCD-12 4-WXYZ-0987"));       // espaço
	EXPECT_FALSE(IsValidKey("XX-ABCD-1234-WXYZ-0987"));
	EXPECT_EQ(Trim("  TS-ABCD-1234-WXYZ-0987\r\n"), "TS-ABCD-1234-WXYZ-0987");
}

TEST(tensho_sidebar, license_key_mask) {
	EXPECT_EQ(MaskKey("TS-ABCD-1234-WXYZ-0987"), "TS-ABCD-\xE2\x80\xA6-0987");
	EXPECT_EQ(MaskKey(""), "");
}

TEST(tensho_sidebar, conf_replaces_and_keeps_other_lines) {
	std::string conf = "lang:pt\r\nlicense_key:TS-OLD0-OLD0-OLD0-OLD0\r\nalpha_100:true\r\n";
	EXPECT_EQ(ConfSet(conf, "license_key", "TS-NEW0-NEW0-NEW0-NEW0"), "lang:pt\r\nlicense_key:TS-NEW0-NEW0-NEW0-NEW0\r\nalpha_100:true\r\n");
	EXPECT_EQ(ConfGet(conf, "license_key").value(), "TS-OLD0-OLD0-OLD0-OLD0");
	EXPECT_EQ(ConfGet(conf, "lang").value(), "pt");
	EXPECT_FALSE(ConfGet(conf, "missing"));
	EXPECT_FALSE(ConfGet(conf, "license"));   // prefixo de outra chave não conta
}

TEST(tensho_sidebar, conf_appends_with_the_files_line_ending) {
	EXPECT_EQ(ConfSet("lang:pt\r\n", "license_key", "K"), "lang:pt\r\nlicense_key:K\r\n");
	EXPECT_EQ(ConfSet("lang:pt\n", "license_key", "K"), "lang:pt\nlicense_key:K\n");
	EXPECT_EQ(ConfSet("lang:pt", "license_key", "K"), "lang:pt\r\nlicense_key:K\r\n");   // sem quebra final
	EXPECT_EQ(ConfSet("", "license_key", "K"), "license_key:K\r\n");
}

TEST(tensho_sidebar, conf_keeps_bom_and_odd_lines) {
	std::string conf = "\xEF\xBB\xBF" "lang:pt\n# comentario\n\nauto_update:false\n";
	std::string out = ConfSet(conf, "license_key", "K");
	EXPECT_EQ(out, conf + "license_key:K\n");
	EXPECT_EQ(out.substr(0, 3), "\xEF\xBB\xBF");
	EXPECT_EQ(ConfRemove(out, "license_key"), conf);
	// duplicatas viram uma só
	EXPECT_EQ(ConfSet("license_key:A\nx:1\nlicense_key:B\n", "license_key", "C"), "license_key:C\nx:1\n");
}

TEST(tensho_sidebar, conf_remove_keeps_everything_else) {
	EXPECT_EQ(ConfRemove("a:1\r\nlicense_key:K\r\nb:2\r\n", "license_key"), "a:1\r\nb:2\r\n");
	EXPECT_EQ(ConfRemove("a:1\r\n", "license_key"), "a:1\r\n");
	EXPECT_EQ(ConfRemove("license_key:K", "license_key"), "");
}

TEST(tensho_sidebar, tool_table) {
	EXPECT_EQ(ToolMacro(ToolId("Fadeworks")), "Fadeworks");
	EXPECT_EQ(ToolMacro("automation/lua/TenshoScripts/-TenshoScripts"), "");
	EXPECT_EQ(ToolMacro("video/play"), "");
	EXPECT_TRUE(IsPaidId(ToolId("Glitch")));
	EXPECT_TRUE(IsPaidId(ToolId("Karaoke FX")));
	EXPECT_TRUE(IsPaidId(ToolId("Curves")));
	EXPECT_TRUE(IsPaidId(ToolId("Rainbow Wave")));
	EXPECT_TRUE(IsPaidId(ToolId("Translator")));
	EXPECT_FALSE(IsPaidId(ToolId("Fadeworks")));
	EXPECT_FALSE(IsPaidId("video/play"));
	EXPECT_STREQ(IconOfId(ToolId("Fadeworks")), "blur");
	EXPECT_EQ(IconOfId(ToolId("Unknown tool")), nullptr);
}

namespace {
std::vector<std::string> AllTools() {
	std::vector<std::string> v;
	for (auto const& t : kTools) v.push_back(ToolId(t.macro));
	std::reverse(v.begin(), v.end());   // fora de ordem de propósito
	return v;
}
}

TEST(tensho_sidebar, layout_sections) {
	auto exists = [](std::string const& id) { return id != "gone/command"; };
	std::vector<std::string> favs = {ToolId("Shake"), "video/play", "gone/command", ToolId("Glitch"), ToolId("Shake"), ""};
	Sections s = BuildLayout(favs, exists, AllTools());
	// favoritas: ordem da lista, sem as que não existem, sem repetição
	EXPECT_EQ(s.favorites, (std::vector<std::string>{ToolId("Shake"), "video/play", ToolId("Glitch")}));
	// ferramentas: ordem do loader, sem as favoritas, sem as pagas
	ASSERT_FALSE(s.tools.empty());
	EXPECT_EQ(s.tools.front(), ToolId("Fadeworks"));
	EXPECT_EQ(std::count(s.tools.begin(), s.tools.end(), ToolId("Shake")), 0);
	for (auto const& id : s.tools) EXPECT_FALSE(IsPaidId(id));
	// exclusivas: as pagas que não são favoritas (Glitch é favorita)
	EXPECT_EQ(s.exclusive, (std::vector<std::string>{ToolId("Karaoke FX"), ToolId("Curves"), ToolId("Rainbow Wave"), ToolId("Translator")}));
	// total: todas as ferramentas aparecem em exatamente um lugar
	EXPECT_EQ(s.tools.size() + s.exclusive.size() + 2, std::size(kTools));
}

TEST(tensho_sidebar, layout_unknown_tool_goes_last_and_empty_favorites) {
	auto exists = [](std::string const&) { return true; };
	std::vector<std::string> tools = {ToolId("Zebra"), ToolId("Fadeworks")};
	Sections s = BuildLayout({}, exists, tools);
	EXPECT_TRUE(s.favorites.empty());
	EXPECT_EQ(s.tools, (std::vector<std::string>{ToolId("Fadeworks"), ToolId("Zebra")}));
	EXPECT_TRUE(s.exclusive.empty());
}

TEST(tensho_sidebar, seed_favorites) {
	auto nine = SeedFavorites({});
	ASSERT_EQ(nine.size(), 9u);
	EXPECT_EQ(nine[0], ToolId("Fadeworks"));
	EXPECT_EQ(nine[1], ToolId("Glitch"));
	EXPECT_EQ(nine[8], ToolId("Fix Lines"));
	// favoritos que já existiam ficam depois, sem repetir as nove
	std::vector<std::string> mine = {"automation/lua/TenshoScripts/-TenshoScripts", ToolId("Glitch")};
	auto seeded = SeedFavorites(mine);
	ASSERT_EQ(seeded.size(), 10u);
	EXPECT_EQ(seeded[1], ToolId("Glitch"));
	EXPECT_EQ(seeded[9], "automation/lua/TenshoScripts/-TenshoScripts");
	EXPECT_EQ(SeedFavorites(seeded), seeded);   // idempotente
}

// Trecho do hotkey.json instalado do usuário (já com a migração tensho-1): contexto Default.
static const char user_hotkey[] = R"raw({
	"Default" : {
		"automation/lua/TenshoScripts/-TenshoScripts" : ["Ctrl-Alt-T"],
		"automation/lua/TenshoScripts/TenshoScripts/Fadeworks" : ["Alt-1"],
		"automation/lua/TenshoScripts/TenshoScripts/Fix Lines" : ["Alt-9"],
		"automation/lua/TenshoScripts/TenshoScripts/Glitch" : ["Alt-2"],
		"automation/lua/TenshoScripts/TenshoScripts/Karaoke FX" : ["Alt-3"],
		"automation/lua/TenshoScripts/TenshoScripts/Rainbow Wave" : ["Alt-4"],
		"automation/lua/TenshoScripts/TenshoScripts/Shake" : ["Alt-5"],
		"automation/lua/TenshoScripts/TenshoScripts/Split Lines" : ["Alt-8"],
		"automation/lua/TenshoScripts/TenshoScripts/Text and Font FX" : ["Alt-7"],
		"automation/lua/TenshoScripts/TenshoScripts/Transform" : ["Alt-6"],
		"tensho/palette" : ["Ctrl-Space"],
		"tensho/preview/detach" : ["Ctrl-F5"],
		"tensho/preview/mode" : ["Shift-F5"],
		"tensho/preview/toggle" : ["F5"],
		"video/focus_seek" : ["Ctrl-Shift-Space"]
	},
	"Subtitle Edit Box" : {
		"edit/color/primary" : ["Alt-1"]
	}
})raw";

TEST(tensho_sidebar, migrate_alt_hotkeys_from_the_users_file) {
	agi::hotkey::Hotkey h("", user_hotkey);
	auto map = h.GetHotkeyMap();
	EXPECT_EQ(MigrateAltHotkeys(map), 9);
	agi::hotkey::Hotkey::HotkeyMap const& m = map;
	for (int n = 1; n <= 9; ++n) {
		std::string cmd = "tensho/favorite/" + std::to_string(n);
		auto it = m.find(cmd);
		ASSERT_NE(it, m.end()) << cmd;
		EXPECT_EQ(it->second.Str(), "Alt-" + std::to_string(n));
		EXPECT_EQ(it->second.Context(), "Default");
		EXPECT_EQ(m.count(ToolId(kAltMacros[n - 1])), 0u) << n;   // a macro perdeu o atalho
	}
	// o resto não muda
	EXPECT_EQ(m.find("automation/lua/TenshoScripts/-TenshoScripts")->second.Str(), "Ctrl-Alt-T");
	EXPECT_EQ(m.find("tensho/palette")->second.Str(), "Ctrl-Space");
	EXPECT_EQ(m.find("edit/color/primary")->second.Context(), "Subtitle Edit Box");
	EXPECT_EQ(m.size(), 15u + 1u);
	// segunda passada: nada a trocar
	EXPECT_EQ(MigrateAltHotkeys(map), 0);
}

TEST(tensho_sidebar, migrate_alt_hotkeys_keeps_user_changes) {
	// Shake (Alt-5) foi movido para Ctrl-5; Transform ganhou um segundo atalho; Fix Lines perdeu o Alt-9
	static const char custom[] = R"raw({
		"Default" : {
			"automation/lua/TenshoScripts/TenshoScripts/Fadeworks" : ["Alt-1"],
			"automation/lua/TenshoScripts/TenshoScripts/Shake" : ["Ctrl-5"],
			"automation/lua/TenshoScripts/TenshoScripts/Transform" : ["Alt-6", "Ctrl-6"],
			"automation/lua/TenshoScripts/TenshoScripts/Glitch" : ["Alt-3"]
		}
	})raw";
	agi::hotkey::Hotkey h("", custom);
	auto map = h.GetHotkeyMap();
	EXPECT_EQ(MigrateAltHotkeys(map), 2);   // só Fadeworks (Alt-1) e Transform (Alt-6)
	EXPECT_EQ(map.count("tensho/favorite/1"), 1u);
	EXPECT_EQ(map.count("tensho/favorite/6"), 1u);
	EXPECT_EQ(map.count("tensho/favorite/2"), 0u);
	EXPECT_EQ(map.count("tensho/favorite/3"), 0u);    // Glitch em Alt-3 é escolha do usuário: fica como está
	EXPECT_EQ(map.find(ToolId("Glitch"))->second.Str(), "Alt-3");
	EXPECT_EQ(map.find(ToolId("Shake"))->second.Str(), "Ctrl-5");
	EXPECT_EQ(map.find(ToolId("Transform"))->second.Str(), "Ctrl-6");
}

TEST(tensho_sidebar, master_menu_not_in_panel) {
	using namespace tensho::sidebar;
	EXPECT_TRUE(IsMasterMenu("automation/lua/TenshoScripts/-TenshoScripts"));
	EXPECT_FALSE(IsMasterMenu("automation/lua/TenshoScripts/TenshoScripts/Fadeworks"));
	EXPECT_FALSE(IsMasterMenu("video/play"));
	auto s = BuildLayout({"automation/lua/TenshoScripts/-TenshoScripts", "video/play"},
	                     [](std::string const&) { return true; }, {});
	ASSERT_EQ(s.favorites.size(), 1u);
	EXPECT_EQ(s.favorites[0], "video/play");
}

TEST(tensho_sidebar, settings_read_the_loader_values_with_its_defaults) {
	std::string conf = "lang:pt\r\nalpha_100:true\r\nauto_update:false\r\nlicense_key:TS-ABCD-1234-WXYZ-0987\r\n";
	EXPECT_EQ(ConfLang(conf), "pt");
	EXPECT_TRUE(ConfBool(conf, kAlpha100ConfKey, false));
	EXPECT_FALSE(ConfBool(conf, kAutoUpdateConfKey, true));
	// sem as linhas: padrão do loader (lang en, alpha_100 false, auto_update true)
	EXPECT_EQ(ConfLang(""), "en");
	EXPECT_FALSE(ConfBool("", kAlpha100ConfKey, false));
	EXPECT_TRUE(ConfBool("lang:pt\n", kAutoUpdateConfKey, true));
	EXPECT_EQ(ConfLang("lang:fr\n"), "en");
	EXPECT_TRUE(ConfBool("alpha_100:talvez\n", kAlpha100ConfKey, true));   // texto estranho: padrão
}

TEST(tensho_sidebar, settings_write_keeps_the_license_key_and_other_lines) {
	std::string conf = "lang:en\r\nlicense_key:TS-ABCD-1234-WXYZ-0987\r\nlast_tool:Fadeworks\r\n";
	std::string out = ConfSet(conf, kLangConfKey, "pt");
	out = ConfSet(out, kAlpha100ConfKey, BoolText(true));
	out = ConfSet(out, kAutoUpdateConfKey, BoolText(false));
	EXPECT_EQ(out, "lang:pt\r\nlicense_key:TS-ABCD-1234-WXYZ-0987\r\nlast_tool:Fadeworks\r\nalpha_100:true\r\nauto_update:false\r\n");
	EXPECT_EQ(ConfGet(out, "license_key").value(), "TS-ABCD-1234-WXYZ-0987");
}
