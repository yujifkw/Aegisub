// Tensho Edition: ícones de linha fina (Tabler Icons, MIT) para os comandos, nas cores do tema (2.3c).
// A tabela comando -> ícone e a montagem do SVG ficam em icons_core.h; aqui só a conversão para wxBitmapBundle.

#pragma once

#include <wx/bmpbndl.h>

#ifdef _WIN32
namespace tensho::icons {

/// Ícone do comando `command` com `size` px lógicos, na cor `text2` do tema (ou `accent` se `active`).
/// Devolve um bundle vazio (IsOk() falso) com o tema `classico` ou se o comando não tem ícone Tensho:
/// quem chama então usa o ícone original.
wxBitmapBundle Bundle(const char *command, int size, bool active = false);

/// Tamanho dos ícones das barras de ferramentas (px lógicos) para a opção `App/Toolbar Icon Size`.
int ToolbarSize(int option_size);

}
#else
namespace tensho::icons {
inline wxBitmapBundle Bundle(const char *, int, bool = false) { return {}; }
inline int ToolbarSize(int option_size) { return option_size; }
}
#endif
