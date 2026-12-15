// Tensho Edition: ícones de linha fina (ver icons.h).

#include "icons.h"
#include "icons_core.h"
#include "theme.h"

#include <algorithm>
#include <map>
#include <tuple>

namespace tensho::icons {

namespace {
std::string HexOf(wxColour const& c) { return Hex(c.Red(), c.Green(), c.Blue()); }
}

wxBitmapBundle Bundle(const char *command, int size, bool active) {
	if (!theme::Modern()) return {};
	Entry const *e = Lookup(command);
	if (!e) return {};

	auto const& pal = theme::Ui();
	std::string color = HexOf(active ? pal.accent : pal.text2);
	std::string accent = HexOf(pal.accent);
	// o cache vale por tema: a chave inclui as cores
	static std::map<std::tuple<std::string, int, std::string, std::string>, wxBitmapBundle> cache;
	auto key = std::make_tuple(std::string(e->command), size, color, accent);
	if (auto it = cache.find(key); it != cache.end()) return it->second;

	std::string svg = BuildSvg(e->icon, color, StripColor(e->strip, accent));
	if (svg.empty()) return {};
	wxBitmapBundle b = wxBitmapBundle::FromSVG(svg.c_str(), wxSize(size, size));
	cache[key] = b;
	return b;
}

wxBitmapBundle ById(const char *icon, int size, wxColour const& color) {
	std::string hex = HexOf(color);
	static std::map<std::tuple<std::string, int, std::string>, wxBitmapBundle> cache;
	auto key = std::make_tuple(std::string(icon), size, hex);
	if (auto it = cache.find(key); it != cache.end()) return it->second;
	std::string svg = BuildSvg(icon, hex, hex);
	if (svg.empty()) return {};
	wxBitmapBundle b = wxBitmapBundle::FromSVG(svg.c_str(), wxSize(size, size));
	cache[key] = b;
	return b;
}

int ToolbarSize(int option_size) {
	return theme::Modern() ? std::max(option_size, 20) : option_size;
}

}
