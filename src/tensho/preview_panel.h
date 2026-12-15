// Tensho Edition: painel "Preview do YouTube", um WebView2 dentro do Aegisub que roda o renderer/app.
// O Aegisub é a fonte da verdade do tempo; o painel só mostra o que o renderer calcula e repassa os
// controles (seek, play, passo) de volta ao Aegisub.

#pragma once

#include <wx/panel.h>
#include <wx/timer.h>

#include <libaegisub/signal.h>

#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace agi { struct Context; }
class wxSizer;
class wxDialog;
class AssDialogue;
class AsyncVideoProvider;

namespace tensho {

class PreviewService;

class PreviewPanel final : public wxPanel {
public:
	/// Cria o painel (escondido) como filho de `parent` e o coloca em `top_sizer`, à direita do vídeo.
	PreviewPanel(agi::Context *context, wxWindow *parent, wxSizer *top_sizer);
	~PreviewPanel() override;

	bool IsPreviewVisible() const { return visible; }
	bool IsDetached() const { return floating; }

	/// Mostra ou esconde o preview (acoplado ou solto, conforme a preferência).
	void ToggleVisible();
	/// Solta numa janela própria ou volta para o painel acoplado.
	void ToggleDetached();

	/// Painel do contexto, ou nullptr.
	static PreviewPanel *Get(agi::Context *context);

private:
	struct Web;       // WebView2 (definido no .cpp)
	struct SelfTest;  // roteiro do teste de fumaça (TENSHO_PREVIEW_SELFTEST)

	using Clock = std::chrono::steady_clock;

	agi::Context *context;
	wxWindow *main_parent;
	wxSizer *top_sizer;
	wxDialog *float_dialog = nullptr;
	wxWindow *sash = nullptr;
	wxWindow *host = nullptr;   ///< janela que hospeda o WebView2
	std::unique_ptr<Web> web;
	std::unique_ptr<PreviewService> service;

	bool visible = false;   ///< preview ligado
	bool floating = false;  ///< solto numa janela própria
	int width = 520;        ///< largura acoplada
	int drag_x = 0;         ///< arraste da divisória
	bool dragging = false;

	// estado do protocolo com a página
	bool page_ready = false;
	std::string last_ytt;
	double last_ytt_ms = 0;
	bool have_ytt = false;
	std::string video_path;      ///< vídeo aberto no Aegisub (vazio se nenhum ou dummy)
	std::string served_path;     ///< arquivo realmente servido (original ou proxy)
	std::string video_url;
	bool proxy_tried = false;
	bool dirty = true;           ///< a legenda mudou desde a última conversão
	bool last_playing = false;
	Clock::time_point last_time_post{};
	Clock::time_point commit_stamp{};
	int ytt_posts = 0;   ///< ytt enviados a pagina (o rev da pagina conta o mesmo)

	wxTimer commit_timer;   ///< debounce de 300 ms após AnnounceCommit
	wxTimer time_timer;     ///< envio atrasado do tempo (limite de ~60 mensagens/s)
	wxTimer poll_timer;     ///< detecta play/stop (o Aegisub não avisa)

	std::vector<agi::signal::Connection> connections;
	std::unique_ptr<SelfTest> selftest;

	void ApplyLayout();
	void Dock();
	void Float();
	void SetVisible(bool v);
	void EnsureWeb();
	void Persist();

	void OnSize(wxSizeEvent &e);
	void OnPageMessage(std::string const& json);
	void Post(std::string const& json);
	void PushState();
	void PushVideo();
	void PushFps();
	void SendTime(bool force);
	void RequestConvert();
	void OnCommit(int type, const AssDialogue *changed);
	void OnVideoProvider(AsyncVideoProvider *provider);
	void OnCommand(std::string const& action, double t, int dir);
	void Diag(std::string const& text);
	void ServeVideo(std::string const& path);
	void OnVideoError();
	void StartSelfTest();
	void StepSelfTest();
	std::string SerializeAss() const;
};

}
