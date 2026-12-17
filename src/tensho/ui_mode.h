// Tensho Edition: modo da interface, Foco ou Clássico (2.3c). Opção `Tensho/UI Mode` ("foco" | "classico").
// O Foco esconde dos menus e das barras os comandos de uso raro para legendar para o YouTube; a lista está em
// ui_mode_core.h. A troca vale na hora (barras e menu são refeitos).

#pragma once

#include <string_view>

class OptionPage;
struct PageSection;

#ifdef _WIN32
namespace tensho::mode {

/// O modo Foco está ligado?
bool Focus();
/// Os itens a esconder no Foco (sempre falso no Clássico).
bool HidesMenuCommand(std::string_view command);
bool HidesGridContextCommand(std::string_view command);
bool HidesSubmenu(std::string_view submenu);
bool HidesToolbarButton(std::string_view command);

/// Preferências > Interface: lista "Modo da interface".
void AddPreferencesRow(OptionPage *page, PageSection section);

}
#else
namespace tensho::mode {
inline bool Focus() { return false; }
inline bool HidesMenuCommand(std::string_view) { return false; }
inline bool HidesGridContextCommand(std::string_view) { return false; }
inline bool HidesSubmenu(std::string_view) { return false; }
inline bool HidesToolbarButton(std::string_view) { return false; }
}
#endif
