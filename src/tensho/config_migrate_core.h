// Tensho Edition: migrações únicas de opções (etapa 2.5). Parte pura: decide o que trocar sem mexer nas opções.

#pragma once

namespace tensho::migrate {

/// Opções de resolução da legenda nova e do aviso ao abrir vídeo de outro tamanho.
struct ResolutionOptions {
	bool use_video_resolution = true;   ///< Subtitle/Default Resolution/Auto
	int width = 1280;                   ///< Subtitle/Default Resolution/Width
	int height = 720;                   ///< Subtitle/Default Resolution/Height
	int mismatch = 0;                   ///< Video/PlayRes Mismatch (0 = nunca, 1 = perguntar, 2 = sempre reamostrar)
	int last_mismatch_choice = 0;       ///< Video/Last PlayRes Mismatch Choice
};

/// O padrão do Edition é legenda nova sempre em 1920x1080, sem perguntar ao abrir vídeo de outro tamanho.
/// Só troca quem ainda está com o padrão antigo do Aegisub: "usar a resolução do primeiro vídeo" ligado com o 1280x720
/// de fábrica, e o aviso em "perguntar" com a última escolha também no padrão (1). Quem já mexeu em qualquer um
/// desses valores fica como está. Devolve true se algo mudou.
inline bool ApplyEditionResolution(ResolutionOptions &o) {
	bool changed = false;
	if (o.use_video_resolution && o.width == 1280 && o.height == 720) {
		o.use_video_resolution = false;
		o.width = 1920;
		o.height = 1080;
		changed = true;
	}
	if (o.mismatch == 1 && o.last_mismatch_choice == 1) {
		o.mismatch = 0;
		o.last_mismatch_choice = 0;
		changed = true;
	}
	return changed;
}

}
