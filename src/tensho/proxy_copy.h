// Tensho Edition: "Criar cópia em 1080p..." (etapa 2.5). Gera, pelo serviço do companion (ffmpeg), uma cópia H.264
// leve do vídeo aberto e a abre no lugar do original, na mesma posição. Parte pura em proxy_core.h.

#pragma once

#include <string>

namespace agi { struct Context; }

#ifdef _WIN32
namespace tensho::proxycopy {

/// Há vídeo aberto (e não é o vídeo de teste).
bool CanCreate(agi::Context const *context);
/// O vídeo aberto é uma cópia e o original conhecido ainda existe.
bool CanRevert(agi::Context const *context);

/// tensho/video/proxy: analisa o vídeo, mostra o progresso (com Cancelar) e abre a cópia.
void Create(agi::Context *context);
/// tensho/video/proxy/revert: volta ao vídeo original guardado no projeto.
void Revert(agi::Context *context);

/// Linhas "proxy start|cancel|revert" do arquivo de comandos de teste. Devolve true se era sua.
bool TestCommand(agi::Context *context, std::string const& line);

}
#endif
