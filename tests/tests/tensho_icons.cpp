// Tensho Edition: testes da parte pura dos ícones de linha fina (src/tensho/icons_core.h).

#include "../../src/tensho/icons_core.h"

#include <main.h>
#include <util.h>

#include <set>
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
