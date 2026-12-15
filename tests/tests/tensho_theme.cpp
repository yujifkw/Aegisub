// Tensho Edition: testes da parte pura do sistema de temas (src/tensho/theme_core.h).

#include "../../src/tensho/theme_core.h"

#include <libaegisub/option.h>
#include <libaegisub/option_value.h>

#include <main.h>
#include <util.h>

using namespace tensho::theme;

TEST(tensho_theme, parse_color_forms) {
	Rgba c;
	ASSERT_TRUE(ParseColor("#1b1b1d", c));
	EXPECT_EQ(Rgba(0x1b, 0x1b, 0x1d, 1.0), c);
	ASSERT_TRUE(ParseColor("#fff", c));
	EXPECT_EQ(Rgba(255, 255, 255, 1.0), c);
	ASSERT_TRUE(ParseColor("rgb(76, 141, 255)", c));
	EXPECT_EQ(Rgba(76, 141, 255, 1.0), c);
	ASSERT_TRUE(ParseColor("rgba(255,255,255,0.09)", c));
	EXPECT_EQ(255, c.r);
	EXPECT_NEAR(0.09, c.a, 1e-9);
	ASSERT_TRUE(ParseColor("rgba(255,255,255,160)", c));   // alfa 0-255 do estilo Aegisub
	EXPECT_NEAR(160 / 255.0, c.a, 1e-9);
	ASSERT_TRUE(ParseColor("#ff000080", c));
	EXPECT_NEAR(128 / 255.0, c.a, 1e-9);
}

TEST(tensho_theme, parse_color_rejects_garbage) {
	Rgba c;
	EXPECT_FALSE(ParseColor("", c));
	EXPECT_FALSE(ParseColor("azul", c));
	EXPECT_FALSE(ParseColor("#12345", c));
	EXPECT_FALSE(ParseColor("rgb(1,2)", c));
	EXPECT_FALSE(ParseColor("rgba(1,2,3)", c));
	EXPECT_FALSE(ParseColor("rgb(a,b,c)", c));
}

TEST(tensho_theme, blend_and_css) {
	Rgba accent{76, 141, 255, 0.25}, surface{35, 35, 38, 1.0};
	Rgba mixed = Blend(accent, surface);
	EXPECT_EQ(45, mixed.r);
	EXPECT_EQ(62, mixed.g);
	EXPECT_EQ(92, mixed.b);
	EXPECT_EQ("#4c8dff", ToCss({76, 141, 255, 1.0}));
	EXPECT_EQ("rgba(255,255,255,0.09)", ToCss({255, 255, 255, 0.09}));
	EXPECT_EQ("rgb(76, 141, 255)", ToAegisub({76, 141, 255, 1.0}));
}

TEST(tensho_theme, system_theme_follows_windows) {
	EXPECT_EQ("tensho-claro", ResolveThemeId("sistema", true));
	EXPECT_EQ("tensho-escuro", ResolveThemeId("sistema", false));
	EXPECT_EQ("tensho-escuro", ResolveThemeId("", false));
	EXPECT_EQ("tensho-claro", ResolveThemeId("  ", true));
}

TEST(tensho_theme, explicit_theme_ignores_windows) {
	EXPECT_EQ("classico", ResolveThemeId("classico", false));
	EXPECT_EQ("tensho-escuro", ResolveThemeId("tensho-escuro", true));
	EXPECT_EQ("meu-tema", ResolveThemeId("meu-tema", true));
}

static const char kTheme[] = R"json({
	"name": "Teste", "dark": true,
	"ui": { "window": "#101010", "accent": "rgb(1,2,3)", "border": "rgba(255,255,255,0.1)" },
	"colour": {
		"Subtitle Grid/Background/Background": "rgb(35, 35, 38)",
		"Subtitle Grid/Standard": "rgb(232, 232, 234)",
		"Audio Display/Waveform": "Green",
		"Subtitle/Syntax/Bold/Tags": true,
		"Schemes/Green/Normal/Hue Offset": 85,
		"Shaded Area Alpha": 0.25,
		"Nao/Existe": "rgb(1, 2, 3)"
	}
})json";

TEST(tensho_theme, parse_theme_reads_ui_and_colour) {
	Theme t;
	std::string err;
	ASSERT_TRUE(ParseTheme(kTheme, t, err)) << err;
	EXPECT_EQ("Teste", t.name);
	EXPECT_TRUE(t.dark);
	EXPECT_EQ(Rgba(0x10, 0x10, 0x10, 1.0), t.ui.window);
	EXPECT_EQ(Rgba(1, 2, 3, 1.0), t.ui.accent);
	EXPECT_NEAR(0.1, t.ui.border.a, 1e-9);
	// o que faltou no bloco ui vem do padrão do modo escuro
	EXPECT_EQ(DefaultUi(true).surface, t.ui.surface);
	EXPECT_EQ(7u, t.colour.size());
}

TEST(tensho_theme, parse_theme_light_defaults) {
	Theme t;
	std::string err;
	ASSERT_TRUE(ParseTheme(R"({"name":"X","dark":false,"colour":{}})", t, err)) << err;
	EXPECT_EQ(DefaultUi(false), t.ui);
}

TEST(tensho_theme, parse_theme_errors) {
	Theme t;
	std::string err;
	EXPECT_FALSE(ParseTheme("{ nao e json", t, err));
	EXPECT_FALSE(err.empty());
	err.clear();
	EXPECT_FALSE(ParseTheme(R"({"ui":{"window":"azul"}})", t, err));
	EXPECT_NE(std::string::npos, err.find("ui.window"));
	err.clear();
	EXPECT_FALSE(ParseTheme(R"({"name": 5})", t, err));
	EXPECT_FALSE(err.empty());
}

static const char kDefaults[] = R"json({
	"Colour": {
		"Subtitle Grid": {
			"Background": { "Background": "rgb(255,255,255)" },
			"Standard": "rgb(0,0,0)",
			"Lines": "rgb(190,190,190)"
		},
		"Audio Display": { "Waveform": "Icy Blue" },
		"Subtitle": { "Syntax": { "Bold": { "Tags": false } } },
		"Schemes": { "Green": { "Normal": { "Hue Offset": 1.5 } } },
		"Shaded Area Alpha": 0.5
	}
})json";

TEST(tensho_theme, apply_colours_maps_option_types) {
	agi::Options opts("", kDefaults, agi::Options::FLUSH_SKIP);
	Theme t;
	std::string err;
	ASSERT_TRUE(ParseTheme(kTheme, t, err)) << err;

	auto errors = ApplyColours(opts, t, {});
	EXPECT_EQ(agi::Color(35, 35, 38), opts.Get("Colour/Subtitle Grid/Background/Background")->GetColor());
	EXPECT_EQ(agi::Color(232, 232, 234), opts.Get("Colour/Subtitle Grid/Standard")->GetColor());
	EXPECT_EQ("Green", opts.Get("Colour/Audio Display/Waveform")->GetString());
	EXPECT_TRUE(opts.Get("Colour/Subtitle/Syntax/Bold/Tags")->GetBool());
	EXPECT_DOUBLE_EQ(85.0, opts.Get("Colour/Schemes/Green/Normal/Hue Offset")->GetDouble());
	EXPECT_DOUBLE_EQ(0.25, opts.Get("Colour/Shaded Area Alpha")->GetDouble());
	// só a opção inexistente falha; as outras foram aplicadas mesmo assim
	ASSERT_EQ(1u, errors.size());
	EXPECT_NE(std::string::npos, errors[0].find("Nao/Existe"));
}

TEST(tensho_theme, apply_colours_resets_missing_keys_to_default) {
	agi::Options opts("", kDefaults, agi::Options::FLUSH_SKIP);
	// o usuário tinha mexido na grade; um tema sem essa chave a devolve ao padrão
	opts.Get("Colour/Subtitle Grid/Lines")->SetColor(agi::Color(1, 2, 3));
	Theme t;
	std::string err;
	ASSERT_TRUE(ParseTheme(R"j({"name":"X","dark":true,"colour":{"Subtitle Grid/Standard":"rgb(9,9,9)"}})j", t, err)) << err;
	ApplyColours(opts, t, {"Subtitle Grid/Lines", "Subtitle Grid/Standard"});
	EXPECT_EQ(agi::Color(190, 190, 190), opts.Get("Colour/Subtitle Grid/Lines")->GetColor());
	EXPECT_EQ(agi::Color(9, 9, 9), opts.Get("Colour/Subtitle Grid/Standard")->GetColor());
}

TEST(tensho_theme, apply_colours_rejects_wrong_type) {
	agi::Options opts("", kDefaults, agi::Options::FLUSH_SKIP);
	Theme t;
	std::string err;
	ASSERT_TRUE(ParseTheme(R"({"name":"X","colour":{"Subtitle Grid/Standard": 5}})", t, err)) << err;
	auto errors = ApplyColours(opts, t, {});
	EXPECT_EQ(1u, errors.size());
	EXPECT_EQ(agi::Color(0, 0, 0), opts.Get("Colour/Subtitle Grid/Standard")->GetColor());
}
