// Tensho Edition: comandos do painel "Preview do YouTube" (tensho/preview/toggle e tensho/preview/detach).
// Registrados pelo sistema de comandos do Aegisub, então aparecem em Atalhos e no menu Vídeo.

#include "command/command.h"

#include "dimensions.h"
#include "palette.h"
#include "preview_panel.h"
#include "proxy_copy.h"
#include "sidebar.h"
#include "speed_button.h"
#include "ui_mode.h"
#include "ytt_export.h"

#include "options.h"

#include "include/aegisub/context.h"
#include "project.h"
#include "video_controller.h"

#include <cmath>

namespace cmd {

namespace {
struct tensho_preview_toggle final : public Command {
	CMD_NAME("tensho/preview/toggle")
	STR_MENU("Preview do &YouTube")
	STR_DISP("Preview do YouTube")
	STR_HELP("Alterna entre o vídeo do Aegisub e o preview das legendas como no YouTube (nos outros modos, mostra ou esconde o preview)")
	CMD_TYPE(COMMAND_TOGGLE)

	bool IsActive(const agi::Context *c) override {
		auto *p = tensho::PreviewPanel::Get(const_cast<agi::Context *>(c));
		return p && p->IsPreviewVisible();
	}

	void operator()(agi::Context *c) override {
		if (auto *p = tensho::PreviewPanel::Get(c)) p->ToggleVisible();
	}
};

struct tensho_preview_mode final : public Command {
	CMD_NAME("tensho/preview/mode")
	STR_MENU("&Modo do preview do YouTube")
	STR_DISP("Modo do preview do YouTube")
	STR_HELP("Troca onde o preview do YouTube aparece: alternado com o vídeo, lado a lado ou numa janela solta")
	CMD_TYPE(COMMAND_NORMAL)

	void operator()(agi::Context *c) override {
		if (auto *p = tensho::PreviewPanel::Get(c)) p->CycleMode();
	}
};

struct tensho_preview_detach final : public Command {
	CMD_NAME("tensho/preview/detach")
	STR_MENU("Soltar preview do YouTube")
	STR_DISP("Soltar preview do YouTube")
	STR_HELP("Solta o preview do YouTube numa janela própria, ou o devolve ao painel")
	CMD_TYPE(COMMAND_TOGGLE)

	bool IsActive(const agi::Context *c) override {
		auto *p = tensho::PreviewPanel::Get(const_cast<agi::Context *>(c));
		return p && p->IsPreviewVisible() && p->IsDetached();
	}

	void operator()(agi::Context *c) override {
		if (auto *p = tensho::PreviewPanel::Get(c)) p->ToggleDetached();
	}
};

struct tensho_palette final : public Command {
	CMD_NAME("tensho/palette")
	STR_MENU("Paleta de comandos...")
	STR_DISP("Paleta de comandos")
	STR_HELP("Busca qualquer comando pelo nome: digite algumas letras e Enter executa (Ctrl+D marca como favorito)")
	CMD_TYPE(COMMAND_NORMAL)

	void operator()(agi::Context *c) override { tensho::palette::Toggle(c); }
};

struct tensho_ui_mode final : public Command {
	CMD_NAME("tensho/ui/mode")
	STR_MENU("Modo &Foco")
	STR_DISP("Modo Foco")
	STR_HELP("Foco mostra só o essencial para legendar para o YouTube; desligado, a interface é a clássica do Aegisub")
	CMD_TYPE(COMMAND_TOGGLE)

	bool IsActive(const agi::Context *) override { return tensho::mode::Focus(); }

	void operator()(agi::Context *) override {
		OPT_SET("Tensho/UI Mode")->SetString(tensho::mode::Focus() ? "classico" : "foco");
	}
};

/// tensho/ytt/export: salva o .ass, abre as opções do YTSubConverter e grava o .ytt ao lado do .ass (2.14).
struct tensho_ytt_export final : public Command {
	CMD_NAME("tensho/ytt/export")
	STR_MENU("Export YTT (YTSubConverter)...")
	STR_DISP("Export YTT (YTSubConverter)")
	STR_HELP("Export YTT (YTSubConverter)")
	CMD_TYPE(COMMAND_VALIDATE)

	bool Validate(const agi::Context *c) override { return tensho::yttexport::CanExport(c); }
	void operator()(agi::Context *c) override { tensho::yttexport::Export(c); }
};

/// tensho/youtube/captions: gerenciador das legendas dos canais do YouTube conectados (0.6.0).
struct tensho_youtube_captions final : public Command {
	CMD_NAME("tensho/youtube/captions")
	STR_MENU("YouTube subtitles...")
	STR_DISP("YouTube subtitles")
	STR_HELP("Send and manage the subtitles of your YouTube channels")

	void operator()(agi::Context *c) override { tensho::yttexport::OpenYouTube(c); }
};

struct tensho_sidebar_toggle final : public Command {
	CMD_NAME("tensho/sidebar/toggle")
	STR_MENU("Painel &Tensho")
	STR_DISP("Painel Tensho")
	STR_HELP("Mostra ou esconde o painel lateral com as ferramentas do TenshoScripts")
	CMD_TYPE(COMMAND_TOGGLE)

	bool IsActive(const agi::Context *c) override { return tensho::sidebar::IsVisible(const_cast<agi::Context *>(c)); }
	void operator()(agi::Context *c) override { tensho::sidebar::ToggleVisible(c); }
};

struct tensho_sidebar_collapse final : public Command {
	CMD_NAME("tensho/sidebar/collapse")
	STR_MENU("Recolher painel Tensho")
	STR_DISP("Recolher painel Tensho")
	STR_HELP("Recolhe o painel lateral so com os icones, ou o abre de novo")
	CMD_TYPE(COMMAND_TOGGLE)

	bool IsActive(const agi::Context *c) override { return tensho::sidebar::IsCollapsed(const_cast<agi::Context *>(c)); }
	void operator()(agi::Context *c) override { tensho::sidebar::ToggleCollapsed(c); }
};

struct tensho_video_proxy final : public Command {
	CMD_NAME("tensho/video/proxy")
	STR_MENU("Create 1080p copy...")
	STR_DISP("Create 1080p copy")
	STR_HELP("Creates a lighter 1080p H.264 copy of the open video, for smoother navigation, and opens it in place of the original")
	CMD_TYPE(COMMAND_VALIDATE)

	bool Validate(const agi::Context *c) override { return tensho::proxycopy::CanCreate(c); }
	void operator()(agi::Context *c) override { tensho::proxycopy::Create(c); }
};

struct tensho_video_proxy_revert final : public Command {
	CMD_NAME("tensho/video/proxy/revert")
	STR_MENU("Back to the original video")
	STR_DISP("Back to the original video")
	STR_HELP("Opens the original video again, in place of the 1080p copy")
	CMD_TYPE(COMMAND_VALIDATE)

	bool Validate(const agi::Context *c) override { return tensho::proxycopy::CanRevert(c); }
	void operator()(agi::Context *c) override { tensho::proxycopy::Revert(c); }
};

/// tensho/video/dimensions: abre o menu das dimensões do vídeo (zoom, proporção, cópia em 1080p) na barra de ferramentas visuais.
struct tensho_video_dimensions final : public Command {
	CMD_NAME("tensho/video/dimensions")
	STR_MENU("Video dimensions...")
	STR_DISP("Video dimensions")
	STR_HELP("Zoom, aspect ratio and the 1080p copy of the video")
	CMD_TYPE(COMMAND_VALIDATE)

	bool Validate(const agi::Context *c) override { return !!c->project->VideoProvider(); }
	void operator()(agi::Context *c) override { tensho::dimensions::ShowMenu(c); }
};

/// tensho/video/zoom/<N>: zoom do vídeo em N % (25..150).
struct tensho_video_zoom final : public Command {
	explicit tensho_video_zoom(int percent) : percent(percent), id("tensho/video/zoom/" + std::to_string(percent)), text(std::to_string(percent) + "%") { }
	const char *name() const override { return id.c_str(); }
	wxString StrMenu(const agi::Context *) const override { return wxString::FromUTF8(text); }
	wxString StrDisplay(const agi::Context *) const override { return wxString::FromUTF8(text); }
	wxString StrHelp() const override { return wxString::Format(_("Set zoom to %d%%"), percent); }
	int Type() const override { return COMMAND_VALIDATE | COMMAND_RADIO; }

	bool Validate(const agi::Context *c) override { return !!c->project->VideoProvider(); }
	bool IsActive(const agi::Context *c) override { return tensho::dimensions::IsZoomPercent(c, percent); }
	void operator()(agi::Context *c) override { tensho::dimensions::SetZoomPercent(c, percent); }

private:
	int percent;
	std::string id, text;
};

struct tensho_video_zoom_fit final : public Command {
	CMD_NAME("tensho/video/zoom/fit")
	STR_MENU("&Fit to window")
	STR_DISP("Fit to window")
	STR_HELP("Picks the largest zoom that keeps the whole video visible in the main window")
	CMD_TYPE(COMMAND_VALIDATE)

	bool Validate(const agi::Context *c) override { return !!c->project->VideoProvider(); }
	void operator()(agi::Context *c) override { tensho::dimensions::FitToWindow(c); }
};

/// tensho/speed/<N>: velocidade de reprodução em N % (25..200).
struct tensho_speed final : public Command {
	explicit tensho_speed(int percent) : percent(percent), id("tensho/speed/" + std::to_string(percent)) { }
	const char *name() const override { return id.c_str(); }
	wxString StrMenu(const agi::Context *) const override { return wxString::Format("%gx", percent / 100.0); }
	wxString StrDisplay(const agi::Context *) const override { return wxString::Format(_("Playback speed: %gx"), percent / 100.0); }
	wxString StrHelp() const override { return _("Playback speed of the video, the audio and the YouTube preview"); }
	int Type() const override { return COMMAND_RADIO; }

	bool IsActive(const agi::Context *c) override { return std::lround(c->videoController->GetSpeed() * 100) == percent; }
	void operator()(agi::Context *c) override { c->videoController->SetSpeed(percent / 100.0); }

private:
	int percent;
	std::string id;
};

/// tensho/speed/slower e faster: a velocidade vizinha.
struct tensho_speed_step final : public Command {
	explicit tensho_speed_step(int dir) : dir(dir) { }
	const char *name() const override { return dir < 0 ? "tensho/speed/slower" : "tensho/speed/faster"; }
	wxString StrMenu(const agi::Context *) const override { return dir < 0 ? _("Slower") : _("Faster"); }
	wxString StrDisplay(const agi::Context *) const override { return dir < 0 ? _("Slower playback") : _("Faster playback"); }
	wxString StrHelp() const override { return _("Playback speed of the video, the audio and the YouTube preview"); }
	CMD_TYPE(COMMAND_NORMAL)

	void operator()(agi::Context *c) override {
		int now = static_cast<int>(std::lround(c->videoController->GetSpeed() * 100));
		c->videoController->SetSpeed(tensho::NextSpeed(now, dir) / 100.0);
	}

private:
	int dir;
};

/// tensho/favorite/1..9: executa a N-esima favorita (Tensho/Favorites), a mesma que o painel lateral mostra com "Alt N".
struct tensho_favorite final : public Command {
	explicit tensho_favorite(int n) : n(n), id("tensho/favorite/" + std::to_string(n)) { }
	const char *name() const override { return id.c_str(); }
	wxString StrMenu(const agi::Context *) const override { return wxString::Format(_("Favorito %d"), n); }
	wxString StrDisplay(const agi::Context *) const override { return wxString::Format(_("Favorito %d"), n); }
	wxString StrHelp() const override { return _("Executa a favorita deste numero (a mesma do painel lateral)"); }
	CMD_TYPE(COMMAND_NORMAL)

	void operator()(agi::Context *c) override { tensho::sidebar::RunFavorite(c, n); }

private:
	int n;
	std::string id;
};
}

void init_tensho() {
	reg(std::make_unique<tensho_preview_toggle>());
	reg(std::make_unique<tensho_preview_mode>());
	reg(std::make_unique<tensho_preview_detach>());
	reg(std::make_unique<tensho_ui_mode>());
	reg(std::make_unique<tensho_palette>());
	reg(std::make_unique<tensho_ytt_export>());
	reg(std::make_unique<tensho_youtube_captions>());
	reg(std::make_unique<tensho_sidebar_toggle>());
	reg(std::make_unique<tensho_sidebar_collapse>());
	reg(std::make_unique<tensho_video_proxy>());
	reg(std::make_unique<tensho_video_proxy_revert>());
	reg(std::make_unique<tensho_video_dimensions>());
	for (int pct : {25, 50, 75, 100, 125, 150}) reg(std::make_unique<tensho_video_zoom>(pct));
	reg(std::make_unique<tensho_video_zoom_fit>());
	for (int pct : tensho::kSpeeds) reg(std::make_unique<tensho_speed>(pct));
	reg(std::make_unique<tensho_speed_step>(-1));
	reg(std::make_unique<tensho_speed_step>(1));
	for (int n = 1; n <= 9; ++n) reg(std::make_unique<tensho_favorite>(n));
}

}
