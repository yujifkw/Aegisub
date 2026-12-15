// Tensho Edition: serviço de conversão ASS para YTT.
// Sobe `TenshoPreview.exe --serve` sob demanda (pipes, sem janela de console) e conversa por linhas JSON.
// Toda a E/S fica em threads próprias; os resultados voltam pela thread da interface.

#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <libaegisub/fs.h>

namespace tensho {

class PreviewService {
public:
	struct ConvertResult {
		bool ok = false;
		std::string ytt;
		std::string error;
		double service_ms = 0;   ///< tempo de conversão medido pelo serviço
		double round_trip_ms = 0; ///< do envio ao recebimento
	};
	struct ProxyResult {
		bool ok = false;
		std::string path;
		std::string error;
		double progress = 0;
		bool done = false;
	};

	/// @param exe_provider devolve o caminho do TenshoPreview.exe (chamado a cada subida do processo)
	explicit PreviewService(std::function<agi::fs::path()> exe_provider);
	~PreviewService();

	/// Pede uma conversão. Só a última requisição pendente importa: resultados de requisições antigas são
	/// descartados e `on_result` roda na thread da interface apenas para a mais nova.
	void Convert(std::string ass, std::function<void(ConvertResult const&)> on_result);

	/// Pede um proxy de vídeo; `on_result` roda na thread da interface (progresso e fim).
	void Proxy(std::string video, std::function<void(ProxyResult const&)> on_result);

	/// Mensagem do último erro de subida/queda do processo (vazio se está tudo bem).
	std::string LastProcessError() const;

private:
	struct Impl;
	std::shared_ptr<Impl> impl;
};

}
