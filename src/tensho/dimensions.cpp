// Tensho Edition: menu das dimensões do vídeo (ver dimensions.h).

#include "dimensions.h"

#include "ui_mode.h"

#include "../include/aegisub/context.h"
#include "../include/aegisub/menu.h"
#include "../project.h"
#include "../video_controller.h"
#include "../video_display.h"
#include "../async_video_provider.h"

#include <libaegisub/exception.h>
#include <libaegisub/log.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <memory>

#include <wx/app.h>
#include <wx/frame.h>
#include <wx/menu.h>

namespace tensho::dimensions {

void SetZoomPercent(agi::Context *c, int percent) {
	if (!c->videoDisplay || !c->project->VideoProvider()) return;
	c->videoController->Stop();
	c->videoDisplay->SetWindowZoom(percent / 100.);
}

bool IsZoomPercent(agi::Context const *c, int percent) {
	return c->videoDisplay && std::abs(c->videoDisplay->GetWindowZoom() - percent / 100.) < 0.0005;
}

void FitToWindow(agi::Context *c) {
	auto *provider = c->project->VideoProvider();
	if (!provider || !c->videoDisplay || !c->parent) return;
	wxSize area = c->parent->GetClientSize();
	double vw = std::max(1, provider->GetWidth()), vh = std::max(1, provider->GetHeight());
	double z = std::min(area.x * 0.55 / vw, area.y * 0.5 / vh);
	z = std::max(0.125, std::floor(z / 0.125) * 0.125);
	c->videoController->Stop();
	c->videoDisplay->SetWindowZoom(z);
}

void ShowMenu(agi::Context *c) {
	// guarda o menu até o próximo (o popup é modal, mas o comando escolhido roda por eventos do menu)
	static std::unique_ptr<wxMenu> menu;
	try {
		menu = menu::GetMenu("tensho/dimensions", (wxID_HIGHEST + 1) + 9100, c);
	}
	catch (agi::Exception const& e) {
		LOG_W("tensho/dimensions") << "menu indisponivel: " << e.GetMessage();
		return;
	}
	menu::OpenPopupMenu(menu.get(), c->parent);
}

bool TestCommand(agi::Context *c, std::string const& line) {
	if (line.rfind("dim ", 0) != 0) return false;
	std::string rest = line.substr(4);
	const char *f = getenv("TENSHO_PREVIEW_DIAG");
	auto diag = [f](std::string const& t) {
		if (!f || !*f) return;
		std::ofstream out(f, std::ios::app | std::ios::binary);
		out << "[dim] " << t << "\n";
	};
	if (rest == "snap") {
		auto *p = c->project->VideoProvider();
		diag("SNAP zoom=" + std::to_string(c->videoDisplay ? c->videoDisplay->GetWindowZoom() : 0.0) +
		     " video=" + std::to_string(p ? p->GetWidth() : 0) + "x" + std::to_string(p ? p->GetHeight() : 0) +
		     " foco=" + std::to_string(mode::Focus() ? 1 : 0));
	}
	else if (rest == "fit") wxTheApp->CallAfter([c] { FitToWindow(c); });
	else if (rest == "menu") wxTheApp->CallAfter([c] { ShowMenu(c); });
	return true;
}

}
