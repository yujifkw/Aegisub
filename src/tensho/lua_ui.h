// Tensho Edition: API Lua `tensho.ui` (etapa 2.5). Janelas das ferramentas do TenshoScripts no visual do Edition:
// o mesmo diálogo do Automation 4 (tensho.ui.display), ou um HTML próprio (tensho.ui.open), numa janela modal
// com WebView2. A parte pura (diálogo <-> JSON) está em lua_ui_core.h; o kit visual em ui-kit/.
//
// Só no Windows; nos outros sistemas a tabela global `tensho` não existe.

#pragma once

#ifdef _WIN32

struct lua_State;

namespace tensho::luaui {

/// Cria a tabela global `tensho` (tensho.ui.display, .open, .launched_from) no estado Lua do script.
void Register(lua_State *L);

/// Marca de onde a macro foi disparada: true = painel lateral ou tensho/favorite/N. O painel liga antes do
/// cmd::call e desliga depois (a macro roda dentro do cmd::call).
void SetLaunchedFromPanel(bool panel);
bool LaunchedFromPanel();

}

#endif
