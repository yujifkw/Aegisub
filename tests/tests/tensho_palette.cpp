// Tensho Edition: testes da busca fuzzy da paleta (src/tensho/palette_match.*).

#include "../../src/tensho/palette_match.h"

#include <main.h>
#include <util.h>

using namespace tensho::palette;

namespace {
std::vector<Candidate> Sample() {
	return {
		{"Fade in/out", "Fade in/out", "automation/lua/fx.lua/Fade in/out", "Aplica fade", 0},                       // 0
		{"Fade (Tensho)", "Fade (Tensho)", "automation/lua/TenshoScripts/Tensho/Fade", "Ferramenta do Tensho", 15},      // 1
		{"Sincronização", "Timing", "time/shift", "Desloca os tempos", 0},                                               // 2
		{"Ferramentas de karaokê", "Karaoke tools", "tool/karaoke", "Abre o karaokê", 0},                                // 3
		{"Tocar", "Play", "video/play", "Toca o vídeo", 0},                                                              // 4
		{"Abrir vídeo", "Open video", "video/open", "Abre um vídeo", 0},                                                 // 5
	};
}
}

TEST(tensho_palette, fold_removes_accents_and_case) {
	EXPECT_EQ(EncodeUtf8(Fold("Sincronização")), "sincronizacao");
	EXPECT_EQ(EncodeUtf8(Fold("ÁÉÍÓÚ Çã")), "aeiou ca");
	EXPECT_EQ(Fold("Ação").size(), 4u);
}

TEST(tensho_palette, match_field_subsequence_and_positions) {
	auto m = MatchField(Fold("video/play"), Fold("vplay"));
	ASSERT_TRUE(m.ok);
	EXPECT_EQ(m.pos, (std::vector<int>{0, 6, 7, 8, 9}));
	EXPECT_FALSE(MatchField(Fold("abc"), Fold("abd")).ok);
	EXPECT_FALSE(MatchField(Fold("ab"), Fold("abc")).ok);
	EXPECT_FALSE(MatchField(Fold("abc"), Fold("")).ok);
}

TEST(tensho_palette, consecutive_and_word_start_beat_scattered) {
	EXPECT_GT(MatchField(Fold("karaoke fx"), Fold("kara")).score, MatchField(Fold("k a r a"), Fold("kara")).score);
	EXPECT_GT(MatchField(Fold("open video"), Fold("ov")).score, MatchField(Fold("xxoxxvxx"), Fold("ov")).score);
	EXPECT_GT(MatchField(Fold("fade"), Fold("fad")).score, MatchField(Fold("xfade"), Fold("fad")).score);
}

TEST(tensho_palette, fad_finds_tensho_fade_first) {
	auto items = Sample();
	auto r = Rank(items, "fad");
	ASSERT_GE(r.size(), 2u);
	EXPECT_EQ(r[0].index, 1u);
	EXPECT_EQ(r[1].index, 0u);
	EXPECT_EQ(r[0].name_pos, (std::vector<int>{0, 1, 2}));
}

TEST(tensho_palette, sinc_finds_sincronizacao_without_accent) {
	auto r = Rank(Sample(), "sinc");
	ASSERT_FALSE(r.empty());
	EXPECT_EQ(r[0].index, 2u);
	r = Rank(Sample(), "SINCRONIZACAO");
	ASSERT_FALSE(r.empty());
	EXPECT_EQ(r[0].index, 2u);
	EXPECT_EQ(r[0].name_pos.size(), 13u);
}

TEST(tensho_palette, kara_finds_karaoke) {
	auto r = Rank(Sample(), "kara");
	ASSERT_FALSE(r.empty());
	EXPECT_EQ(r[0].index, 3u);
}

TEST(tensho_palette, vplay_finds_video_play_by_internal_name) {
	auto r = Rank(Sample(), "vplay");
	ASSERT_FALSE(r.empty());
	EXPECT_EQ(r[0].index, 4u);
}

TEST(tensho_palette, english_name_and_help_text_match) {
	auto r = Rank(Sample(), "timing");
	ASSERT_FALSE(r.empty());
	EXPECT_EQ(r[0].index, 2u);
	r = Rank(Sample(), "desloca");   // só no texto de ajuda
	ASSERT_EQ(r.size(), 1u);
	EXPECT_EQ(r[0].index, 2u);
	EXPECT_TRUE(r[0].name_pos.empty());
}

TEST(tensho_palette, no_match_and_empty_query) {
	EXPECT_TRUE(Rank(Sample(), "zzqx").empty());
	EXPECT_EQ(Rank(Sample(), "").size(), Sample().size());
	EXPECT_EQ(Rank(Sample(), "   ").size(), Sample().size());
}

TEST(tensho_palette, segments_mark_matched_letters) {
	auto s = Segments("Fade in", {0, 1, 5});
	ASSERT_EQ(s.size(), 4u);
	EXPECT_EQ(s[0], (std::pair<std::string, bool>{"Fa", true}));
	EXPECT_EQ(s[1], (std::pair<std::string, bool>{"de ", false}));
	EXPECT_EQ(s[2], (std::pair<std::string, bool>{"i", true}));
	EXPECT_EQ(s[3], (std::pair<std::string, bool>{"n", false}));
	auto u = Segments("Ação", {1});
	ASSERT_EQ(u.size(), 3u);
	EXPECT_EQ(u[1].first, "ç");
}
