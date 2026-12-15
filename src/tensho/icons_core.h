// Tensho Edition: parte pura (sem wxWidgets) dos ícones de linha fina (2.3c): tabela comando -> ícone do
// Tabler Icons (MIT, ver icons/LICENSE-tabler.txt) e montagem do SVG com a cor do tema. Testada em
// tests/tests/tensho_icons.cpp. A conversão para wxBitmapBundle está em icons.cpp.

#pragma once

#include <cstdio>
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
	{"audio/opt/spectrum", "chart-histogram"}, {"app/toggle/global_hotkeys", "keyboard"}, {"audio/karaoke", "microphone"},
	// caixa de edição
	{"edit/style/bold", "bold"}, {"edit/style/italic", "italic"}, {"edit/style/underline", "underline"},
	{"edit/style/strikeout", "strikethrough"}, {"edit/font", "letter-case"},
	{"edit/color/primary", "brush-strip", Strip::Primary}, {"edit/color/secondary", "brush-strip", Strip::Secondary},
	{"edit/color/outline", "brush-strip", Strip::Outline}, {"edit/color/shadow", "brush-strip", Strip::Shadow},
	{"grid/line/next/create", "plus"},
};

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
/// Devolve vazio se o ícone não existe.
inline std::string BuildSvg(std::string_view icon_id, std::string_view color, std::string_view strip_color) {
	const char *body = BodyOf(icon_id);
	if (!body) return {};
	std::string s = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"";
	s += color;
	s += "\" stroke-width=\"1.75\" stroke-linecap=\"round\" stroke-linejoin=\"round\">";
	s += body;
	s += "</svg>";
	for (size_t p; (p = s.find("@strip@")) != std::string::npos;) s.replace(p, 7, strip_color);
	return s;
}

}
