// Tensho Edition: "Exportar YTT (YTSubConverter)..." (etapa 2.14). Salva o .ass, abre a janela com as opções do
// YTSubConverter (companion: TenshoPreview.exe --export-ytt) e grava o .ytt ao lado do .ass, com o mesmo nome.
// Parte pura (argumentos e leitura da resposta) em ytt_export_core.h.

#pragma once

namespace agi { struct Context; }

#ifdef _WIN32
namespace tensho::yttexport {

/// Há legendas abertas e nenhuma exportação em andamento.
bool CanExport(agi::Context const *context);

/// tensho/ytt/export: pede para salvar (se preciso), abre a janela de opções e mostra a confirmação com o caminho.
void Export(agi::Context *context);

/// tensho/youtube/captions: salva o .ass e abre a janela que gerencia as legendas dos canais conectados.
void OpenYouTube(agi::Context *c);

}
#endif
