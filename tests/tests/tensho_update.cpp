// Tensho Edition: testes do botão "Atualizar" (src/tensho/update_core.h).

#include "../../src/tensho/update_core.h"

#include <main.h>

using namespace tensho;

TEST(tensho_update, parse_check) {
	update::Message m;
	ASSERT_TRUE(update::Parse(R"({"kind":"full","version":"0.7.0","notes":"a\nb"})", m));
	EXPECT_EQ(update::Kind::Full, m.kind);
	EXPECT_EQ("0.7.0", m.version);
	EXPECT_EQ("a\nb", m.notes);
	EXPECT_EQ(-1, m.percent);
	ASSERT_TRUE(update::Parse(R"({"kind":"none"})", m));
	EXPECT_EQ(update::Kind::None, m.kind);
	EXPECT_EQ("", m.version);
	ASSERT_TRUE(update::Parse(R"({"kind":"full"})", m));   // sem versão não há o que oferecer
	EXPECT_EQ(update::Kind::None, m.kind);
	EXPECT_FALSE(update::Parse("lixo", m));
}

TEST(tensho_update, parse_download) {
	update::Message m;
	ASSERT_TRUE(update::Parse(R"({"progress":0.29})", m));
	EXPECT_EQ(29, m.percent);
	ASSERT_TRUE(update::Parse(R"({"setup":"C:\\Usuários\\a.exe","sha256":"ab"})", m));
	EXPECT_EQ("C:\\Usuários\\a.exe", m.setup);
	EXPECT_EQ("ab", m.sha256);
	EXPECT_EQ(-1, m.percent);
	ASSERT_TRUE(update::Parse(R"({"error":"sem rede"})", m));
	EXPECT_EQ("sem rede", m.error);
}

TEST(tensho_update, plain_notes) {
	EXPECT_EQ("Novidades\n- um", update::PlainNotes("**Novidades**\r\n- `um`\n\n", 10));
	EXPECT_EQ("a\nb\n...", update::PlainNotes("a\nb\nc\nd", 2));
	EXPECT_EQ("", update::PlainNotes("", 5));
}

TEST(tensho_update, install_arguments) {
	EXPECT_EQ(L"--update-install \"C:\\a b.exe\" --sha256 ff --wait-pid 12 --lang pt --open \"D:\\x y.ass\"",
		update::InstallArguments(L"C:\\a b.exe", L"ff", 12, L"D:\\x y.ass", true));
	EXPECT_EQ(L"--update-install \"a\" --sha256 ff --wait-pid 1 --lang en", update::InstallArguments(L"a", L"ff", 1, L"", false));
}
