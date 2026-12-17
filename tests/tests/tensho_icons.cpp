// Tensho Edition: testes da parte pura dos ícones de linha fina (src/tensho/icons_core.h).

#include "../../src/tensho/icons_core.h"

#include <main.h>
#include <util.h>

#include <set>
#include <string_view>
#include <string>

using namespace tensho;

TEST(tensho_icons, every_mapped_icon_exists) {
	for (auto const& e : icons::kMap) {
		SCOPED_TRACE(e.command);
		EXPECT_NE(nullptr, icons::BodyOf(e.icon)) << e.icon;
	}
}

TEST(tensho_icons, commands_are_unique) {
	std::set<std::string> seen;
	for (auto const& e : icons::kMap) EXPECT_TRUE(seen.insert(e.command).second) << e.command;
}

TEST(tensho_icons, lookup) {
	ASSERT_NE(nullptr, icons::Lookup("subtitle/open"));
	EXPECT_STREQ("folder-open", icons::Lookup("subtitle/open")->icon);
	EXPECT_EQ(nullptr, icons::Lookup("comando/que/nao/existe"));
	EXPECT_EQ(icons::Strip::Shadow, icons::Lookup("edit/color/shadow")->strip);
}

TEST(tensho_icons, svg_uses_theme_colours) {
	std::string svg = icons::BuildSvg("check", "#9a9aa2", "#4c8dff");
	EXPECT_NE(std::string::npos, svg.find("stroke=\"#9a9aa2\""));
	EXPECT_EQ(std::string::npos, svg.find("currentColor"));
	EXPECT_EQ(std::string::npos, svg.find("@strip@"));
	std::string brush = icons::BuildSvg("brush-strip", "#9a9aa2", "#f5a524");
	EXPECT_NE(std::string::npos, brush.find("#f5a524"));
	EXPECT_EQ(std::string::npos, brush.find("@strip@"));
	EXPECT_TRUE(icons::BuildSvg("nao-existe", "#000000", "#000000").empty());
}

TEST(tensho_icons, hex) {
	EXPECT_EQ("#4c8dff", icons::Hex(0x4c, 0x8d, 0xff));
	EXPECT_EQ("#4c8dff", icons::StripColor(icons::Strip::Primary, "#4c8dff"));
}

TEST(tensho_icons, duotone_every_mask_points_to_existing_paths) {
	for (auto const& d : icons::kDuo) {
		SCOPED_TRACE(d.id);
		const char *body = icons::BodyOf(d.id);
		ASSERT_NE(nullptr, body) << d.id;
		unsigned paths = 0;
		for (std::string_view b = body; (b.find("<path")) != std::string_view::npos; b = b.substr(b.find("<path") + 5)) ++paths;
		EXPECT_EQ(0u, d.mask >> paths) << "mascara acima do ultimo caminho";
		EXPECT_NE(0u, d.mask);
	}
}

TEST(tensho_icons, duotone_paints_only_the_secondary_paths) {
	// settings: o caminho 1 (miolo) e secundário; o 0 (dentes) fica no traço principal
	std::string svg = icons::BuildSvg("settings", "#ffffff", "#ffffff", "#8a8a92");
	auto first = svg.find("<path");
	auto second = svg.find("<path", first + 1);
	ASSERT_NE(std::string::npos, second);
	EXPECT_EQ(std::string::npos, svg.substr(first, second - first).find("stroke-opacity"));
	EXPECT_NE(std::string::npos, svg.substr(second).find("stroke=\"#8a8a92\" stroke-opacity=\"0.45\""));
	// sem cor secundária, ou ícone fora da tabela: uma cor só
	EXPECT_EQ(std::string::npos, icons::BuildSvg("settings", "#ffffff", "#ffffff").find("stroke-opacity"));
	EXPECT_EQ(std::string::npos, icons::BuildSvg("plus", "#ffffff", "#ffffff", "#8a8a92").find("stroke-opacity"));
	EXPECT_EQ(0u, icons::SecondaryMask("plus"));
}

TEST(tensho_icons, duotone_covers_the_most_used_icons) {
	EXPECT_GE(sizeof(icons::kDuo) / sizeof(icons::kDuo[0]), 40u);
}

// 2.15: botão YTT da coluna de ferramentas visuais
TEST(tensho_icons, ytt_export_button_has_its_icon) {
	auto const *e = icons::Lookup("tensho/ytt/export");
	ASSERT_NE(nullptr, e);
	EXPECT_STREQ("file-ytt", e->icon);
	EXPECT_NE(nullptr, icons::BodyOf("file-ytt"));
	EXPECT_NE(0u, icons::SecondaryMask("file-ytt"));
}
