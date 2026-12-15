// Tensho Edition: comandos do painel "Preview do YouTube" (tensho/preview/toggle e tensho/preview/detach).
// Registrados pelo sistema de comandos do Aegisub, então aparecem em Atalhos e no menu Vídeo.

#include "command/command.h"

#include "preview_panel.h"

#include "include/aegisub/context.h"

namespace cmd {

namespace {
struct tensho_preview_toggle final : public Command {
	CMD_NAME("tensho/preview/toggle")
	STR_MENU("Preview do &YouTube")
	STR_DISP("Preview do YouTube")
	STR_HELP("Mostra ou esconde o painel com o preview das legendas como no YouTube")
	CMD_TYPE(COMMAND_TOGGLE)

	bool IsActive(const agi::Context *c) override {
		auto *p = tensho::PreviewPanel::Get(const_cast<agi::Context *>(c));
		return p && p->IsPreviewVisible();
	}

	void operator()(agi::Context *c) override {
		if (auto *p = tensho::PreviewPanel::Get(c)) p->ToggleVisible();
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
}

void init_tensho() {
	reg(std::make_unique<tensho_preview_toggle>());
	reg(std::make_unique<tensho_preview_detach>());
}

}
