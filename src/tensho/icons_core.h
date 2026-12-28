// Tensho Edition: parte pura (sem wxWidgets) dos ícones de linha fina (2.3c): tabela comando -> ícone do
// Tabler Icons (MIT, ver icons/LICENSE-tabler.txt) e montagem do SVG com a cor do tema. Testada em
// tests/tests/tensho_icons.cpp. A conversão para wxBitmapBundle está em icons.cpp.

#pragma once

#include <cstdio>
#include <initializer_list>
#include <string>
#include <string_view>

namespace tensho::icons {

struct Body {
	const char *id;
	const char *svg;   ///< só as formas; sem o <svg> externo
};

inline const Body kBodies[] = {
#include "icons_data.inc"
};

/// Faixa de cor do ícone de pincel (cores do estilo): primária, secundária, borda, sombra.
enum class Strip { None, Primary, Secondary, Outline, Shadow };

struct Entry {
	const char *command;   ///< nome do comando do Aegisub (ex.: "subtitle/open")
	const char *icon;      ///< id do ícone em kBodies (nome do SVG do Tabler, sem extensão)
	Strip strip = Strip::None;
};

/// Tabela comando -> ícone. Comando fora da tabela mantém o ícone original do Aegisub.
inline const Entry kMap[] = {
	// barra principal
	{"subtitle/new", "file-plus"}, {"subtitle/open", "folder-open"}, {"subtitle/save", "device-floppy"},
	{"video/jump", "clock-play"}, {"video/zoom/in", "zoom-in"}, {"video/zoom/out", "zoom-out"},
	{"video/jump/start", "player-skip-back"}, {"video/jump/end", "player-skip-forward"},
	{"time/snap/start_video", "arrow-bar-to-left"}, {"time/snap/end_video", "arrow-bar-to-right"},
	{"subtitle/select/visible", "select-all"}, {"time/snap/scene", "magnet"}, {"time/frame/current", "frame"},
	{"tool/style/manager", "palette"}, {"subtitle/properties", "adjustments"}, {"subtitle/attachment", "paperclip"},
	{"tool/font_collector", "typography"}, {"am/meta", "code"}, {"time/shift", "arrows-horizontal"},
	{"tool/style/assistant", "wand"}, {"tool/translation_assistant", "language"}, {"tool/resampleres", "arrows-diagonal"},
	{"tool/time/postprocess", "clock-cog"}, {"tool/time/kanji", "music"}, {"subtitle/spellcheck", "abc"},
	{"app/options", "settings"}, {"grid/tag/cycle_hiding", "eye-off"},
	// barra do vídeo
	{"video/play", "player-play"}, {"video/play/line", "repeat-once"}, {"video/stop", "player-pause"},
	{"video/opt/autoscroll", "arrow-autofit-down"},
	// ferramentas visuais
	{"video/tool/cross", "pointer"}, {"video/tool/drag", "arrows-move"}, {"video/tool/rotate/z", "rotate-clockwise-2"},
	{"video/tool/rotate/xy", "3d-cube-sphere"}, {"video/tool/perspective", "perspective"},
	{"video/tool/scale", "arrows-maximize"}, {"video/tool/clip", "crop"}, {"video/tool/vector_clip", "vector-bezier"},
	{"help/video", "help"},
	// barra do áudio
	{"time/prev", "chevron-left"}, {"time/next", "chevron-right"}, {"audio/play/selection", "player-play"},
	{"audio/play/line", "repeat-once"}, {"audio/stop", "player-stop"},
	{"audio/play/selection/before", "rewind-backward-5"}, {"audio/play/selection/after", "rewind-forward-5"},
	{"audio/play/selection/begin", "player-track-prev"}, {"audio/play/selection/end", "player-track-next"},
	{"audio/play/to_end", "player-skip-forward"}, {"time/lead/in", "arrow-bar-right"}, {"time/lead/out", "arrow-bar-left"},
	{"audio/commit", "check"}, {"audio/go_to", "map-pin"}, {"audio/opt/autocommit", "checks"},
	{"audio/opt/autonext", "corner-down-right"}, {"audio/opt/autoscroll", "arrow-autofit-right"},
	{"audio/opt/vertical_link", "link"}, {"audio/opt/spectrum", "chart-histogram"}, {"app/toggle/global_hotkeys", "keyboard"}, {"audio/karaoke", "microphone"},
	// caixa de edição
	{"edit/style/bold", "bold"}, {"edit/style/italic", "italic"}, {"edit/style/underline", "underline"},
	{"edit/style/strikeout", "strikethrough"}, {"edit/font", "letter-case"},
	{"edit/color/primary", "brush-strip", Strip::Primary}, {"edit/color/secondary", "brush-strip", Strip::Secondary},
	{"edit/color/outline", "brush-strip", Strip::Outline}, {"edit/color/shadow", "brush-strip", Strip::Shadow},
	{"grid/line/next/create", "plus"},
	// dimensões do vídeo (2.6)
	{"tensho/video/dimensions", "aspect-ratio"},
	// exportar YTT (2.15)
	{"tensho/ytt/export", "file-ytt"},
	// legendas do YouTube (0.6.0)
	{"tensho/youtube/captions", "youtube-upload"},
	// editar estilo (2.7)
	{"tensho/style/edit", "pencil"},
};

/// Ícones duotone (2.6): para cada ícone, máscara (bit i = i-ésimo `<path>`) dos caminhos "secundários", o detalhe
/// interno (miolo da engrenagem, trilha do interruptor, hastes dos sliders...). Eles são pintados em `text2` a ~45 % de
/// opacidade; os primários ficam em `text` (ou `accent` no estado ativo). Ícone fora da tabela fica numa cor só.
struct Duo {
	const char *id;
	unsigned mask;
};

constexpr unsigned Bits(std::initializer_list<int> idx) {
	unsigned m = 0;
	for (int i : idx) m |= 1u << i;
	return m;
}

inline const Duo kDuo[] = {
	{"settings", Bits({1})}, {"adjustments", Bits({1, 2, 4, 5, 7, 8})}, {"adjustments-horizontal", Bits({1, 2, 4, 5, 7, 8})},
	{"3d-cube-sphere", Bits({6, 7, 8, 9, 10, 11})}, {"abc", Bits({1})},
	{"arrow-autofit-down", Bits({0})}, {"arrow-autofit-right", Bits({0})},
	{"arrow-bar-left", Bits({3})}, {"arrow-bar-right", Bits({3})}, {"arrow-bar-to-left", Bits({3})}, {"arrow-bar-to-right", Bits({3})},
	{"arrows-diagonal", Bits({1, 3})}, {"arrows-horizontal", Bits({2})}, {"arrows-maximize", Bits({1, 3, 5, 7})},
	{"arrows-move", Bits({1, 3, 5, 7})}, {"aspect-ratio", Bits({1, 2})}, {"blur", Bits({1, 2, 3, 4, 5, 6})},
	{"bold", Bits({1})}, {"brightness-half", Bits({1})}, {"chart-histogram", Bits({1, 2, 3, 4})}, {"checks", Bits({1})},
	{"clock-cog", Bits({2, 3, 4, 5, 6, 7})}, {"clock-edit", Bits({0})}, {"clock-play", Bits({2})}, {"code", Bits({2})},
	{"color-filter", Bits({2})}, {"color-picker", Bits({0})}, {"crop", Bits({1})}, {"cut", Bits({2, 3})},
	{"device-floppy", Bits({2})}, {"device-mobile-vibration", Bits({3})}, {"eye", Bits({0})}, {"eye-off", Bits({0})},
	{"file-plus", Bits({0})}, {"file-ytt", Bits({0})}, {"frame", Bits({0, 1})}, {"help", Bits({0})}, {"italic", Bits({0, 1})}, {"key", Bits({1})},
	{"keyboard", Bits({1, 2, 3, 4, 5, 6, 7})}, {"language", Bits({1, 2})},
	{"layout-sidebar-right-collapse", Bits({0})}, {"layout-sidebar-right-expand", Bits({0})},
	{"letter-case", Bits({2, 3})}, {"lock", Bits({1})}, {"magnet", Bits({1, 2})}, {"map-pin", Bits({0})},
	{"microphone-2", Bits({1})}, {"microphone", Bits({1, 2, 3})}, {"music", Bits({3})}, {"palette", Bits({1, 2, 3})},
	{"player-skip-back", Bits({1})}, {"player-skip-forward", Bits({1})}, {"rainbow", Bits({1, 2})}, {"repeat-once", Bits({2})},
	{"rewind-backward-5", Bits({2})}, {"rewind-forward-5", Bits({1})}, {"rotate-clockwise-2", Bits({1, 2, 3, 4, 5})},
	{"select-all", Bits({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16})}, {"strikethrough", Bits({1})},
	{"transform", Bits({0, 3})}, {"typography", Bits({0, 1, 2})}, {"underline", Bits({1})},
	{"vector-bezier", Bits({3, 4, 5, 6})}, {"wand", Bits({1, 2, 3})}, {"youtube-upload", Bits({0})}, {"zoom-in", Bits({1, 2})}, {"zoom-out", Bits({1})},
	// 2.7: ícones dos campos da edição, do botão de vínculo do áudio e das linhas do painel
	{"stack-2", Bits({1, 2})}, {"clock", Bits({1})}, {"flag", Bits({1})}, {"hourglass", Bits({0, 1})}, {"user", Bits({1})},
	{"pencil", Bits({1})}, {"link", Bits({0})}, {"unlink", Bits({0, 3, 4, 5})},
};

inline unsigned SecondaryMask(std::string_view icon_id) {
	for (auto const& d : kDuo) if (icon_id == d.id) return d.mask;
	return 0;
}

inline const Entry *Lookup(std::string_view command) {
	for (auto const& e : kMap) if (command == e.command) return &e;
	return nullptr;
}

inline const char *BodyOf(std::string_view id) {
	for (auto const& b : kBodies) if (id == b.id) return b.svg;
	return nullptr;
}

/// Cor `#rrggbb` da faixa do pincel. A primária segue o destaque do tema; as outras são fixas.
inline std::string StripColor(Strip s, std::string_view accent_hex) {
	switch (s) {
	case Strip::Primary: return std::string(accent_hex);
	case Strip::Secondary: return "#f5a524";
	case Strip::Outline: return "#30a46c";
	case Strip::Shadow: return "#8e8e96";
	default: return std::string(accent_hex);
	}
}

inline std::string Hex(int r, int g, int b) {
	char buf[16];
	snprintf(buf, sizeof(buf), "#%02x%02x%02x", r, g, b);
	return buf;
}

/// SVG completo (24x24, traço fino) com o traço em `color` (`#rrggbb`) e a faixa em `strip_color`.
/// Se `secondary` (`#rrggbb`) não for vazio e o ícone tiver caminhos secundários (kDuo), eles saem em `secondary`
/// com `secondary_opacity`. Devolve vazio se o ícone não existe.
inline std::string BuildSvg(std::string_view icon_id, std::string_view color, std::string_view strip_color,
                            std::string_view secondary = {}, std::string_view secondary_opacity = "0.45") {
	const char *body = BodyOf(icon_id);
	if (!body) return {};
	std::string s = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"";
	s += color;
	s += "\" stroke-width=\"1.75\" stroke-linecap=\"round\" stroke-linejoin=\"round\">";
	unsigned mask = secondary.empty() ? 0 : SecondaryMask(icon_id);
	if (!mask) {
		s += body;
	}
	else {
		// marca cada <path> secundário com a própria cor/opacidade (o atributo do elemento vale mais que o do <svg>)
		std::string_view b = body;
		int idx = 0;
		for (size_t pos = 0;;) {
			size_t at = b.find("<path", pos);
			s.append(b.substr(pos, at == std::string_view::npos ? std::string_view::npos : at - pos));
			if (at == std::string_view::npos) break;
			s += "<path";
			if (idx < 32 && (mask & (1u << idx))) {
				s += " stroke=\"";
				s += secondary;
				s += "\" stroke-opacity=\"";
				s += secondary_opacity;
				s += "\"";
			}
			++idx;
			pos = at + 5;
		}
	}
	s += "</svg>";
	for (size_t p; (p = s.find("@strip@")) != std::string::npos;) s.replace(p, 7, strip_color);
	return s;
}

}
