// Tensho Edition: migrações únicas de opções (ver config_migrate.h).

#include "config_migrate.h"
#include "config_migrate_core.h"

#include "options.h"

#include <libaegisub/color.h>
#include <libaegisub/exception.h>
#include <libaegisub/option.h>
#include <libaegisub/option_value.h>

#include <algorithm>
#include <string>
#include <vector>

namespace tensho::migrate {

void Run() {
	auto migrations = OPT_GET("Tensho/Config Migrations")->GetListString();
	auto done = [&](const char *id) { return std::find(migrations.begin(), migrations.end(), id) != migrations.end(); };

	// 2.5: resolução padrão 1920x1080, sem perguntar ao abrir vídeo de outro tamanho
	if (!done("2.5-resolution")) {
		ResolutionOptions o;
		o.use_video_resolution = OPT_GET("Subtitle/Default Resolution/Auto")->GetBool();
		o.width = static_cast<int>(OPT_GET("Subtitle/Default Resolution/Width")->GetInt());
		o.height = static_cast<int>(OPT_GET("Subtitle/Default Resolution/Height")->GetInt());
		o.mismatch = static_cast<int>(OPT_GET("Video/PlayRes Mismatch")->GetInt());
		o.last_mismatch_choice = static_cast<int>(OPT_GET("Video/Last PlayRes Mismatch Choice")->GetInt());
		if (ApplyEditionResolution(o)) {
			OPT_SET("Subtitle/Default Resolution/Auto")->SetBool(o.use_video_resolution);
			OPT_SET("Subtitle/Default Resolution/Width")->SetInt(o.width);
			OPT_SET("Subtitle/Default Resolution/Height")->SetInt(o.height);
			OPT_SET("Video/PlayRes Mismatch")->SetInt(o.mismatch);
			OPT_SET("Video/Last PlayRes Mismatch Choice")->SetInt(o.last_mismatch_choice);
		}
		migrations.emplace_back("2.5-resolution");
	}

	// 2.7: forma de onda mais alta e karaoke confirmando sozinho
	if (!done("2.7-audio")) {
		AudioOptions o;
		o.display_height = static_cast<int>(OPT_GET("Audio/Display Height")->GetInt());
		o.auto_commit = OPT_GET("Audio/Auto/Commit")->GetBool();
		if (ApplyEditionAudio(o)) {
			OPT_SET("Audio/Display Height")->SetInt(o.display_height);
			OPT_SET("Audio/Auto/Commit")->SetBool(o.auto_commit);
		}
		migrations.emplace_back("2.7-audio");
	}

	// 2.12: comentários e pastas com cor própria no tema escuro. Quem aplicou o tensho-escuro antes da versão
	// final do tema ficou com as cores antigas (quase iguais ao fundo), e o tema só repinta ao ser trocado.
	// Troca só o valor que ainda for exatamente o antigo: cor escolhida pelo usuário fica como está.
	if (!done("2.12-grid-colours")) {
		struct Swap { const char *opt, *old_value, *new_value; };
		static const Swap swaps[] = {
			{"Colour/Subtitle Grid/Background/Comment", "rgb(38, 40, 54)", "rgb(50, 41, 70)"},
			{"Colour/Subtitle Grid/Background/Selected Comment", "rgb(44, 54, 78)", "rgb(74, 60, 106)"},
			{"Colour/Subtitle Grid/Background/Open Fold", "rgb(42, 42, 46)", "rgb(50, 44, 31)"},
			{"Colour/Subtitle Grid/Background/Closed Fold", "rgb(54, 54, 60)", "rgb(72, 58, 30)"},
		};
		for (auto const& s : swaps) {
			try {
				if (OPT_GET(s.opt)->GetColor() == agi::Color(s.old_value))
					OPT_SET(s.opt)->SetColor(agi::Color(s.new_value));
			} catch (agi::Exception const&) { }
		}
		migrations.emplace_back("2.12-grid-colours");
	}

	// 0.6.0: padrões do vídeo fictício
	if (!done("0.6-dummy")) {
		DummyOptions o;
		o.width = static_cast<int>(OPT_GET("Video/Dummy/Last/Width")->GetInt());
		o.height = static_cast<int>(OPT_GET("Video/Dummy/Last/Height")->GetInt());
		o.length = static_cast<int>(OPT_GET("Video/Dummy/Last/Length")->GetInt());
		o.pattern = OPT_GET("Video/Dummy/Pattern")->GetBool();
		o.blue = OPT_GET("Colour/Video Dummy/Last Colour")->GetColor() == agi::Color("rgb(47, 163, 254)");
		bool was_blue = o.blue;
		if (ApplyEditionDummy(o)) {
			OPT_SET("Video/Dummy/Last/Width")->SetInt(o.width);
			OPT_SET("Video/Dummy/Last/Height")->SetInt(o.height);
			OPT_SET("Video/Dummy/Last/Length")->SetInt(o.length);
			OPT_SET("Video/Dummy/Pattern")->SetBool(o.pattern);
			if (was_blue) OPT_SET("Colour/Video Dummy/Last Colour")->SetColor(agi::Color("rgb(54, 54, 54)"));
		}
		migrations.emplace_back("0.6-dummy");
	}

	OPT_SET("Tensho/Config Migrations")->SetListString(std::move(migrations));
}

}
