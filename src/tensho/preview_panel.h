// Tensho Edition: painel "Preview do YouTube", um WebView2 dentro do Aegisub que roda o renderer/app.
// O Aegisub é a fonte da verdade do tempo; o painel só mostra o que o renderer calcula e repassa os
// controles (seek, play, passo) de volta ao Aegisub.

#pragma once

#include <wx/panel.h>
#include <wx/timer.h>

#include <libaegisub/signal.h>

#include <chrono>
#include <filesystem>
#include <functional>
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

/// Pasta de dados e argumentos do WebView2: as janelas das ferramentas (lua_ui.cpp) usam os mesmos do painel
/// Preview, porque o WebView2 exige opções iguais para ambientes que compartilham a pasta.
std::wstring WebViewUserDataFolder();
std::wstring WebViewBrowserArgs();
/// TenshoPreview.exe (o companion), do jeito que o painel o acha.
std::filesystem::path CompanionExePath();

/// Onde o preview aparece (opção Tensho/Preview/Mode: "alternado", "lado a lado", "solto").
enum class PreviewMode { Alternate, Side, Float };

class PreviewPanel final : public wxPanel {
public:
	/// Cria o painel (escondido) como filho de `parent` e o coloca em `top_sizer`, à direita do vídeo.
	PreviewPanel(agi::Context *context, wxWindow *parent, wxSizer *top_sizer);
	~PreviewPanel() override;

	/// Preview ligado. No modo alternado é o mesmo que "o lado YouTube está aparecendo".
	bool IsPreviewVisible() const { return visible; }
	bool IsDetached() const { return mode == PreviewMode::Float; }
	PreviewMode GetMode() const { return mode; }
	bool IsAlternate() const { return mode == PreviewMode::Alternate; }
	/// Modo alternado com o lado YouTube na tela.
	bool IsYoutubeSide() const { return mode == PreviewMode::Alternate && visible; }

	/// Mostra ou esconde o preview; no modo alternado troca Aegisub <-> YouTube.
	void ToggleVisible();
	/// Solta numa janela própria ou volta para o modo anterior.
	void ToggleDetached();
	/// Passa ao próximo modo: alternado -> lado a lado -> solto -> alternado.
	void CycleMode();
	void SetMode(PreviewMode m);
	/// Modo alternado: escolhe o lado (true = YouTube). Fora dele não faz nada.
	void SetSide(bool youtube);
	/// Nome do modo para mostrar ao usuário (já traduzido).
	wxString ModeLabel() const;

	/// Painel do contexto, ou nullptr.
	static PreviewPanel *Get(agi::Context *context);

	/// O VideoBox (e o VideoDisplay dentro dele) avisa que existe: o seletor Aegisub | YouTube chama isto.
	/// `refresh` é chamado quando o estado do preview muda (para o seletor se redesenhar).
	static void RegisterBox(agi::Context *context, wxWindow *box, wxWindow *display, std::function<void()> refresh);
	static void UnregisterBox(agi::Context *context, wxWindow *box);
	/// A caixa de vídeo precisa ficar visível mesmo sem vídeo (YouTube no lugar do vídeo)?
	static bool WantsVideoBox(agi::Context *context);
	/// O VideoDisplay mudou de tamanho ou de lugar (zoom, layout): o host do modo alternado copia o novo retângulo.
	static void DisplayLayoutChanged(agi::Context *context);
	/// Uma ferramenta visual foi ativada: no modo alternado volta sozinho para o Aegisub.
	static void VisualToolActivated(agi::Context *context);

private:
	struct Web;       // WebView2 (definido no .cpp)
	struct SelfTest;  // roteiro do teste de fumaça (TENSHO_PREVIEW_SELFTEST)

	using Clock = std::chrono::steady_clock;

	agi::Context *context;
	wxWindow *main_parent;
	wxSizer *top_sizer;
	wxDialog *float_dialog = nullptr;
	wxWindow *sash = nullptr;
	wxWindow *host = nullptr;   ///< janela que hospeda o WebView2 (filha do painel, ou do VideoBox no modo alternado)
	wxWindow *host_display = nullptr;   ///< VideoDisplay que o host cobre no modo alternado
	std::unique_ptr<Web> web;
	std::unique_ptr<PreviewService> service;

	bool visible = false;   ///< preview ligado
	PreviewMode mode = PreviewMode::Alternate;
	PreviewMode prev_docked = PreviewMode::Alternate;   ///< modo para onde voltar ao fechar a janela solta
	int theme_listener = 0;
	int width = 520;        ///< largura acoplada
	int drag_x = 0;         ///< arraste da divisória
	bool dragging = false;

	// estado do protocolo com a página
	bool page_ready = false;
	std::string last_ytt;
	double last_ytt_ms = 0;
	bool have_ytt = false;
	std::string video_path;      ///< vídeo aberto no Aegisub (vazio se nenhum; "?dummy:..." se for o fictício)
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
	wxTimer cmd_timer;      ///< só nos testes de fumaça: lê comandos de um arquivo (TENSHO_PREVIEW_CMDFILE)

	std::vector<agi::signal::Connection> connections;
	std::unique_ptr<SelfTest> selftest;

	void ApplyLayout();
	void Dock();
	void Float();
	void AttachToBox();
	void ReleaseHost();
	void Unplace();
	void Place();
	void FollowDisplay();
	void OnDisplayGeometry(wxEvent &e);
	void OnBoxChanged();
	void RefreshSelectors();
	void UpdateVideoBoxVisibility();
	void ApplyTheme();
	void PushMode();
	void FocusGrid();
	void SetVisible(bool v);
	void EnsureWeb();
	void Persist();

	void OnSize(wxSizeEvent &e);
	void OnPageMessage(std::string const& json);
	void Post(std::string const& json);
	void PushState();
	void PushVideo();
	void SyncVideoSource();
	void PushSpeed();
	std::string CurrentVideo() const;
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
	std::string Snapshot();
	void PollCmdFile();
	std::string SerializeAss() const;
};

}
