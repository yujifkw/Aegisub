// Tensho Edition: paleta de comandos (2.2), aberta por tensho/palette (Ctrl-Space). Janela sem moldura com busca
// fuzzy (palette_match.h) sobre todos os comandos registrados; favoritos e recentes ficam nas opções
// `Tensho/Favorites` e `Tensho/Palette/Recent`.

#pragma once

#include <string>

namespace agi { struct Context; }

namespace tensho::palette {

/// Abre a paleta sobre a janela principal; se já estiver aberta, fecha.
void Toggle(agi::Context *context);

/// Comandos de teste de fumaça (arquivo de TENSHO_PREVIEW_CMDFILE): "palette", "ptype <texto>",
/// "pclear", "pkey up|down|pgup|pgdn|enter|esc|fav", "psnap". Devolve true se a linha era sua.
bool TestCommand(agi::Context *context, std::string const& line);

}
