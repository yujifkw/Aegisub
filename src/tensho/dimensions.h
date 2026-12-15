// Tensho Edition: menu "dimensões do vídeo" da barra vertical de ferramentas visuais (2.6). No modo Foco, o zoom, a
// proporção (aspect ratio) e a cópia em 1080p saem da barra de baixo do vídeo e ficam neste menu, ao lado das ferramentas.

#pragma once

#include <string>

namespace agi { struct Context; }

#ifdef _WIN32
namespace tensho::dimensions {

/// Abre o popup (zoom, ajustar à janela, proporção e a cópia em 1080p) na posição do mouse.
void ShowMenu(agi::Context *context);

/// Zoom do vídeo em porcentagem (25, 50, 75...). Não faz nada sem vídeo acoplado.
void SetZoomPercent(agi::Context *context, int percent);
bool IsZoomPercent(agi::Context const *context, int percent);

/// Maior zoom (múltiplo de 12,5 %) com o vídeo inteiro cabendo na metade da altura e em 55 % da largura da janela principal.
void FitToWindow(agi::Context *context);

/// Linhas "dim snap", "dim fit" e "dim menu" do arquivo de comandos de teste. Devolve true se era sua.
bool TestCommand(agi::Context *context, std::string const& line);

}
#endif
