// Tensho Edition: testes do título da janela (src/tensho/title_core.h).

#include "../../src/tensho/title_core.h"

#include <main.h>

using namespace tensho;

TEST(tensho_title, short_version) {
	EXPECT_EQ("0.6.0", title::ShortVersion("0.6.0"));
	EXPECT_EQ("0.6.0", title::ShortVersion("0.6.0-teste10"));
	EXPECT_EQ("0.5.2", title::ShortVersion("0.5.2.beta"));
	EXPECT_EQ("", title::ShortVersion("lixo"));
	EXPECT_EQ("", title::ShortVersion(""));
}

TEST(tensho_title, app_name) {
	EXPECT_EQ("Aegisub Tensho Edition v0.6.0", title::AppName("0.6.0-teste10"));
	EXPECT_EQ("Aegisub Tensho Edition", title::AppName(""));
}
