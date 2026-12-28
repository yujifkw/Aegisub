// Tensho Edition: testes das partes puras do comando de cópia em 1080p e das migrações de opções (etapa 2.5).

#include "../../src/tensho/config_migrate_core.h"
#include "../../src/tensho/proxy_core.h"

#include <main.h>

using namespace tensho::proxycopy;
using tensho::migrate::ApplyEditionResolution;
using tensho::migrate::ResolutionOptions;

TEST(tensho_proxy, light_codec_up_to_1080_needs_no_copy) {
	EXPECT_EQ(Decide(1080, "h264"), Verdict::NotNeeded);
	EXPECT_EQ(Decide(720, "H264"), Verdict::NotNeeded);
	EXPECT_EQ(Decide(480, "avc1"), Verdict::NotNeeded);
}

TEST(tensho_proxy, heavy_codecs_may_generate_even_at_1080_or_less) {
	EXPECT_EQ(Decide(1080, "hevc"), Verdict::Generate);
	EXPECT_EQ(Decide(1080, "av1"), Verdict::Generate);
	EXPECT_EQ(Decide(720, "vp9"), Verdict::Generate);
	EXPECT_EQ(Decide(1080, ""), Verdict::Generate);       // sem codec (probe falhou): o usuário pediu, gera
}

TEST(tensho_proxy, above_1080_always_generates) {
	EXPECT_EQ(Decide(2160, "h264"), Verdict::Generate);
	EXPECT_EQ(Decide(1081, "h264"), Verdict::Generate);
	EXPECT_FALSE(NeedsProbe(2160));                        // acima de 1080 nem precisa do codec
	EXPECT_TRUE(NeedsProbe(1080));
	EXPECT_TRUE(NeedsProbe(480));
}

TEST(tensho_proxy, recognises_copy_files_by_folder_and_name) {
	EXPECT_TRUE(LooksLikeCopy("C:\\Users\\x\\AppData\\Local\\TenshoEdition\\proxies\\Meu video-1080p-ab12cd34.mp4"));
	EXPECT_TRUE(LooksLikeCopy("C:/a/proxies/v-1080p-AB12CD34.mp4"));
	EXPECT_TRUE(LooksLikeCopy("C:/a/proxies/x-720p-00000000.mp4"));
	EXPECT_FALSE(LooksLikeCopy("C:/a/videos/v-1080p-ab12cd34.mp4"));       // pasta errada
	EXPECT_FALSE(LooksLikeCopy("C:/a/proxies/v-1080p-ab12cd3.mp4"));       // hash curto
	EXPECT_FALSE(LooksLikeCopy("C:/a/proxies/v-1080-ab12cd34.mp4"));       // sem o p
	EXPECT_FALSE(LooksLikeCopy("C:/a/proxies/v-1080p-ab12cd34.mkv"));
	EXPECT_FALSE(LooksLikeCopy("v-1080p-ab12cd34.mp4"));
}

TEST(tensho_migrate, old_aegisub_defaults_become_the_edition_defaults) {
	ResolutionOptions o;   // 1280x720, usar a resolução do vídeo, aviso = perguntar (padrões do Aegisub)
	o.mismatch = 1;
	o.last_mismatch_choice = 1;
	EXPECT_TRUE(ApplyEditionResolution(o));
	EXPECT_FALSE(o.use_video_resolution);
	EXPECT_EQ(o.width, 1920);
	EXPECT_EQ(o.height, 1080);
	EXPECT_EQ(o.mismatch, 0);
	EXPECT_EQ(o.last_mismatch_choice, 0);
	EXPECT_FALSE(ApplyEditionResolution(o));   // idempotente
}

TEST(tensho_migrate, user_choices_are_kept) {
	ResolutionOptions o;
	o.use_video_resolution = false;   // já desligou
	o.width = 1280;
	o.height = 720;
	o.mismatch = 2;                   // "sempre reamostrar" é escolha do usuário
	o.last_mismatch_choice = 0;
	EXPECT_FALSE(ApplyEditionResolution(o));
	EXPECT_EQ(o.width, 1280);
	EXPECT_EQ(o.mismatch, 2);

	ResolutionOptions p;              // usar a resolução do vídeo, mas com tamanho próprio: não é o padrão
	p.width = 1024;
	p.height = 576;
	EXPECT_FALSE(ApplyEditionResolution(p));
	EXPECT_TRUE(p.use_video_resolution);
}

TEST(tensho_migrate, audio_defaults_2_7) {
	tensho::migrate::AudioOptions o;   // 200 e auto-commit desligado: padrões do Aegisub
	EXPECT_TRUE(tensho::migrate::ApplyEditionAudio(o));
	EXPECT_EQ(o.display_height, 260);
	EXPECT_TRUE(o.auto_commit);
	EXPECT_FALSE(tensho::migrate::ApplyEditionAudio(o));   // idempotente

	tensho::migrate::AudioOptions small;   // divisor arrastado para baixo (ex.: 178 no config do usuário)
	small.display_height = 178;
	small.auto_commit = true;
	EXPECT_TRUE(tensho::migrate::ApplyEditionAudio(small));
	EXPECT_EQ(small.display_height, 260);

	tensho::migrate::AudioOptions tall;    // quem aumentou o áudio de propósito fica como está
	tall.display_height = 320;
	tall.auto_commit = true;
	EXPECT_FALSE(tensho::migrate::ApplyEditionAudio(tall));
	EXPECT_EQ(tall.display_height, 320);
}

TEST(tensho_migrate, dummy_defaults_0_6) {
	tensho::migrate::DummyOptions o;
	EXPECT_TRUE(tensho::migrate::ApplyEditionDummy(o));
	EXPECT_EQ(1920, o.width);
	EXPECT_EQ(1080, o.height);
	EXPECT_EQ(7193, o.length);
	EXPECT_TRUE(o.pattern);
	EXPECT_FALSE(tensho::migrate::ApplyEditionDummy(o));

	tensho::migrate::DummyOptions mine;   // escolhido pelo usuário: fica
	mine.width = 1080; mine.height = 1920; mine.length = 5000; mine.blue = false;
	EXPECT_FALSE(tensho::migrate::ApplyEditionDummy(mine));
	EXPECT_FALSE(mine.pattern);
}
