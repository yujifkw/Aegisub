// Tensho Edition: migrações únicas de opções (ver config_migrate.h).

#include "config_migrate.h"
#include "config_migrate_core.h"

#include "options.h"

#include <libaegisub/option.h>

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

	OPT_SET("Tensho/Config Migrations")->SetListString(std::move(migrations));
}

}
