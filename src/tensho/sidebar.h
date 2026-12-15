// Tensho Edition: painel lateral (2.4). Coluna recolhível à direita da janela principal com as ferramentas do
// TenshoScripts (favoritas no topo, ferramentas, exclusivas com cadeado) e o campo da chave de licença.
// As favoritas são as de `Tensho/Favorites` (as mesmas da paleta); as nove primeiras respondem a Alt-1..9
// pelos comandos tensho/favorite/N. Parte pura em sidebar_core.h.

#pragma once

#include <string>

namespace agi { struct Context; }
class wxSizer;
class wxWindow;

#ifdef _WIN32
namespace tensho::sidebar {

/// Cria o painel (dentro de um cartão) e o põe em `root`, à direita do que já estiver lá.
void Create(agi::Context *context, wxWindow *parent, wxSizer *root);

bool IsVisible(agi::Context *context);
bool IsCollapsed(agi::Context *context);
/// tensho/sidebar/toggle e tensho/sidebar/collapse (gravam as opções; o painel acompanha).
void ToggleVisible(agi::Context *context);
void ToggleCollapsed(agi::Context *context);

/// tensho/favorite/N (1..9): executa a N-ésima favorita; apita se não houver ou não estiver disponível.
void RunFavorite(agi::Context *context, int n);

/// Comandos de teste de fumaça (arquivo de TENSHO_PREVIEW_CMDFILE): "sb snap", "sb click <nome>",
/// "sb move <nome> up|down", "sb fav <nome>", "sb text <chave>", "sb save", "sb remove", "sb collapse", "sb toggle".
/// Devolve true se a linha era sua.
bool TestCommand(agi::Context *context, std::string const& line);

}
#endif
