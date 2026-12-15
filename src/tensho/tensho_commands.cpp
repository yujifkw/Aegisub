// Tensho Edition: comandos do painel "Preview do YouTube" (tensho/preview/toggle e tensho/preview/detach).
// Registrados pelo sistema de comandos do Aegisub, então aparecem em Atalhos e no menu Vídeo.

#include "command/command.h"

#include "palette.h"
#include "preview_panel.h"
#include "ui_mode.h"

#include "options.h"

#include "include/aegisub/context.h"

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
}

void init_tensho() {
	reg(std::make_unique<tensho_preview_toggle>());
	reg(std::make_unique<tensho_preview_mode>());
	reg(std::make_unique<tensho_preview_detach>());
	reg(std::make_unique<tensho_ui_mode>());
	reg(std::make_unique<tensho_palette>());
}

}
