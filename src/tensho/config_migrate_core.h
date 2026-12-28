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

/// 2.7: opções do áudio. O padrão do Edition é a forma de onda mais alta (260 em vez dos 200 de fábrica) e o
/// karaokê confirmando sozinho ao mover a divisão de uma sílaba (`Audio/Auto/Commit`).
struct AudioOptions {
	int display_height = 200;    ///< Audio/Display Height
	bool auto_commit = false;    ///< Audio/Auto/Commit
};

inline constexpr int kAudioHeightOld = 200;
inline constexpr int kAudioHeightNew = 260;

/// Só troca o que ainda está no padrão antigo: altura até 200 (o 200 de fábrica ou menos, por arrasto do divisor;
/// quem aumentou o áudio de propósito fica como está) e auto-commit desligado. Devolve true se algo mudou.
inline bool ApplyEditionAudio(AudioOptions &o) {
	bool changed = false;
	if (o.display_height <= kAudioHeightOld) { o.display_height = kAudioHeightNew; changed = true; }
	if (!o.auto_commit) { o.auto_commit = true; changed = true; }
	return changed;
}

/// 0.6.0: vídeo fictício do Edition (1080p, xadrez cinza, 5 minutos). A janela guarda o último uso, então quem já abriu o
/// programa tem os padrões antigos salvos: troca só o que ainda está neles.
struct DummyOptions {
	int width = 1280, height = 720, length = 40000;
	bool blue = true;       ///< a cor ainda é a azul de fábrica
	bool pattern = false;
};

inline bool ApplyEditionDummy(DummyOptions &o) {
	bool changed = false;
	if (o.width == 1280 && o.height == 720) { o.width = 1920; o.height = 1080; changed = true; }
	if (o.length == 40000) { o.length = 7193; changed = true; }
	if (o.blue) { o.blue = false; o.pattern = true; changed = true; }
	return changed;
}

}
