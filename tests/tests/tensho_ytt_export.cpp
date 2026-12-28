// Tensho Edition: testes da parte pura do "Exportar YTT" (src/tensho/ytt_export_core.h).

#include "../../src/tensho/ytt_export_core.h"

#include <main.h>

using namespace tensho::yttexport;

TEST(tensho_ytt_export, parses_success) {
	auto r = ParseReply("{\"ok\":true,\"path\":\"C:\\\\Subs\\\\a b\\\\ep1.ytt\"}\n");
	EXPECT_TRUE(r.ok);
	EXPECT_FALSE(r.cancelled);
	EXPECT_EQ(r.path, "C:\\Subs\\a b\\ep1.ytt");
}

TEST(tensho_ytt_export, parses_cancel_and_error) {
	auto c = ParseReply("{\"ok\":false,\"cancelled\":true}");
	EXPECT_FALSE(c.ok);
	EXPECT_TRUE(c.cancelled);
	auto e = ParseReply("{\"ok\":false,\"error\":\"o .ytt j\\u00e1 existe: x\"}");
	EXPECT_FALSE(e.ok);
	EXPECT_FALSE(e.cancelled);
	EXPECT_EQ(e.error, "o .ytt j\xC3\xA1 existe: x");
}

TEST(tensho_ytt_export, utf8_path_and_noise_before_json) {
	auto r = ParseReply("warning: something\n{\"ok\":true,\"path\":\"D:\\\\\xE3\x82\xA2\\\\a.ytt\"}");
	EXPECT_TRUE(r.ok);
	EXPECT_EQ(r.path, "D:\\\xE3\x82\xA2\\a.ytt");
}

TEST(tensho_ytt_export, empty_output_is_an_error) {
	auto r = ParseReply("");
	EXPECT_FALSE(r.ok);
	EXPECT_FALSE(r.error.empty());
}

TEST(tensho_ytt_export, command_line_quoting) {
	EXPECT_EQ(Quote(L"C:\\a b\\c.ass"), L"\"C:\\a b\\c.ass\"");
	EXPECT_EQ(Quote(L"C:\\dir\\"), L"\"C:\\dir\\\\\"");           // barra final dobrada antes da aspa de fechamento
	EXPECT_EQ(Quote(L"a\"b"), L"\"a\\\"b\"");
	EXPECT_EQ(Arguments(L"C:\\x\\a.ass", true, true), L"--export-ytt \"C:\\x\\a.ass\" --lang pt --theme dark");
	EXPECT_EQ(Arguments(L"C:\\x\\a.ass", false, false), L"--export-ytt \"C:\\x\\a.ass\" --lang en");
}

TEST(tensho_ytt_export, youtube_arguments) {
	EXPECT_EQ(L"--youtube --lang pt --theme dark", tensho::yttexport::YouTubeArguments(L"", true, true));
	EXPECT_EQ(L"--youtube \"C:\\a b\\x.ass\" --lang en", tensho::yttexport::YouTubeArguments(L"C:\\a b\\x.ass", false, false));
}
