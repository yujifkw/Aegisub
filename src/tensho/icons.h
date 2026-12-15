// Tensho Edition: ícones de linha fina (Tabler Icons, MIT) para os comandos, nas cores do tema (2.3c).
// A tabela comando -> ícone e a montagem do SVG ficam em icons_core.h; aqui só a conversão para wxBitmapBundle.

#pragma once

#include <wx/bmpbndl.h>
#include <wx/colour.h>

#ifdef _WIN32
namespace tensho::icons {

/// Ícone do comando `command` com `size` px lógicos, duotone: principal em `text` do tema (ou `accent` se `active`) e
/// detalhe interno em `text2` a 45 % (ver kDuo em icons_core.h).
/// Devolve um bundle vazio (IsOk() falso) com o tema `classico` ou se o comando não tem ícone Tensho:
/// quem chama então usa o ícone original.
wxBitmapBundle Bundle(const char *command, int size, bool active = false);

/// Ícone do Tabler pelo id (nome do SVG, ex.: "blur"), `size` px lógicos, traço na cor `color`. Vale em todos os temas
/// (o painel lateral usa). Com `secondary`, o detalhe interno do ícone (kDuo) sai nessa cor a 45 %. Devolve um bundle vazio
/// se o id não existe.
wxBitmapBundle ById(const char *icon, int size, wxColour const& color, wxColour const& secondary = wxNullColour);

/// Tamanho dos ícones das barras de ferramentas (px lógicos) para a opção `App/Toolbar Icon Size`.
int ToolbarSize(int option_size);

}
#else
namespace tensho::icons {
inline wxBitmapBundle Bundle(const char *, int, bool = false) { return {}; }
inline wxBitmapBundle ById(const char *, int, wxColour const&, wxColour const& = wxNullColour) { return {}; }
inline int ToolbarSize(int option_size) { return option_size; }
}
#endif
