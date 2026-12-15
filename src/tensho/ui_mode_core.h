// Tensho Edition: parte pura do modo Foco/Clássico (2.3c): o que o Foco esconde dos menus e das barras de
// ferramentas. O modo Clássico não esconde nada. Testada em tests/tests/tensho_icons.cpp.
//
// O Foco mostra só o essencial para legendar para o YouTube (YTT). Os menus continuam os mesmos (Arquivo, Editar,
// Legendas, Sincronização, Vídeo, Áudio, Automação, Exibir e Ajuda); somem os comandos de uso raro nesse fluxo.

#pragma once

#include <algorithm>
#include <iterator>
#include <string_view>

namespace tensho::mode {

/// Comandos que o Foco tira dos menus. Os atalhos de teclado continuam funcionando.
inline constexpr std::string_view kFocusHiddenMenu[] = {
	// Arquivo
	"subtitle/open/charset", "subtitle/open/autosave", "tool/export", "subtitle/attachment", "tool/font_collector",
	"app/new_window",
	// Editar
	"edit/line/paste/over",
	// Legendas
	"tool/style/assistant", "tool/resampleres", "edit/line/recombine", "edit/line/split/by_karaoke",
	"grid/fold/open_all", "grid/fold/close_all", "grid/fold/clear_all", "grid/swap",
	// Sincronização
	"tool/time/postprocess", "tool/time/kanji", "time/snap/scene",
	// Vídeo
	"video/open/dummy", "video/details", "timecode/open", "timecode/save", "timecode/close",
	"keyframe/open", "keyframe/save", "keyframe/close", "video/show_overscan", "video/reset_pan",
	// Áudio
	"audio/open/blank", "audio/open/noise",
	// Ajuda
	"help/irc", "help/bugs",
};

/// Submenus (pelo nome em default_menu.json) que o Foco tira.
inline constexpr std::string_view kFocusHiddenSubmenu[] = {
	"main/subtitle/sort lines", "main/subtitle/sort selected lines", "main/timing/make times continuous",
	"main/video/override ar",
};

/// Botões que o Foco tira das barras de ferramentas (principal, vídeo, ferramentas visuais e áudio).
inline constexpr std::string_view kFocusHiddenToolbar[] = {
	// principal: ficam novo/abrir/salvar, ir para o tempo, encaixar início/fim/quadro, estilos, propriedades,
	// automação, deslocar, assistente de tradução, ortografia e opções
	"video/zoom/in", "video/zoom/out", "video/jump/start", "video/jump/end", "subtitle/select/visible",
	"time/snap/scene", "subtitle/attachment", "tool/font_collector", "tool/style/assistant", "tool/resampleres",
	"tool/time/postprocess", "tool/time/kanji", "grid/tag/cycle_hiding",
	// áudio: ficam os passos, tocar seleção/linha, parar, lead in/out, confirmar, ir para e as opções de auto
	"audio/play/selection/before", "audio/play/selection/after", "audio/play/selection/begin",
	"audio/play/selection/end", "audio/play/to_end", "app/toggle/global_hotkeys", "audio/karaoke",
	// ferramentas visuais: ficam cruz, mover, girar Z, escala e recorte
	"video/tool/rotate/xy", "video/tool/perspective", "video/tool/vector_clip", "help/video",
};

namespace detail {
template<size_t N>
bool in(std::string_view const (&list)[N], std::string_view s) { return std::find(std::begin(list), std::end(list), s) != std::end(list); }
}

inline bool FocusHidesMenuCommand(std::string_view command) { return detail::in(kFocusHiddenMenu, command); }
inline bool FocusHidesSubmenu(std::string_view submenu) { return detail::in(kFocusHiddenSubmenu, submenu); }
inline bool FocusHidesToolbarButton(std::string_view command) { return detail::in(kFocusHiddenToolbar, command); }

/// Valor da opção `Tensho/UI Mode` -> Foco? ("classico" é o Clássico; qualquer outra coisa é o padrão, Foco.)
inline bool IsFocusValue(std::string_view option) { return option != "classico"; }

}
