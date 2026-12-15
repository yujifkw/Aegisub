// Tensho Edition: parte pura (sem wxWidgets) do sistema de temas: leitura do JSON do tema, cores e
// escolha do tema "sistema". Fica em um cabeçalho para os testes (tests/tests/tensho_theme.cpp) usarem
// sem montar a interface. A aplicação (opções, janelas, Windows) está em theme.cpp.

#pragma once

#include <libaegisub/cajun/elements.h>
#include <libaegisub/cajun/reader.h>
#include <libaegisub/color.h>
#include <libaegisub/exception.h>
#include <libaegisub/option.h>
#include <libaegisub/option_value.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tensho::theme {

/// Cor com alfa em fração (0 a 1), como no CSS.
struct Rgba {
	int r = 0, g = 0, b = 0;
	double a = 1.0;
	bool operator==(Rgba const&) const = default;
};

namespace detail {
inline std::string_view trim(std::string_view s) {
	while (!s.empty() && isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
	while (!s.empty() && isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
	return s;
}
inline int hexv(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}
inline int clamp255(double v) { return static_cast<int>(std::lround(std::clamp(v, 0.0, 255.0))); }
}

/// Lê `#rgb`, `#rrggbb`, `#rrggbbaa`, `rgb(r,g,b)` e `rgba(r,g,b,a)` (a de 0 a 1; acima de 1 vale 0 a 255).
inline bool ParseColor(std::string_view text, Rgba &out) {
	std::string_view s = detail::trim(text);
	if (s.empty()) return false;
	if (s[0] == '#') {
		s.remove_prefix(1);
		int v[8];
		if (s.size() != 3 && s.size() != 6 && s.size() != 8) return false;
		for (size_t i = 0; i < s.size(); ++i) if ((v[i] = detail::hexv(s[i])) < 0) return false;
		if (s.size() == 3) out = {v[0] * 17, v[1] * 17, v[2] * 17, 1.0};
		else {
			out = {v[0] * 16 + v[1], v[2] * 16 + v[3], v[4] * 16 + v[5], 1.0};
			if (s.size() == 8) out.a = (v[6] * 16 + v[7]) / 255.0;
		}
		return true;
	}
	bool has_alpha = s.rfind("rgba(", 0) == 0;
	if (!has_alpha && s.rfind("rgb(", 0) != 0) return false;
	size_t open = s.find('(');
	if (s.back() != ')') return false;
	std::string inner(s.substr(open + 1, s.size() - open - 2));
	std::vector<double> nums;
	std::stringstream ss(inner);
	std::string part;
	while (std::getline(ss, part, ',')) {
		std::string t(detail::trim(part));
		if (t.empty()) return false;
		char *end = nullptr;
		double d = std::strtod(t.c_str(), &end);
		if (end == t.c_str() || *end) return false;
		nums.push_back(d);
	}
	if (nums.size() != (has_alpha ? 4u : 3u)) return false;
	out = {detail::clamp255(nums[0]), detail::clamp255(nums[1]), detail::clamp255(nums[2]), 1.0};
	if (has_alpha) out.a = std::clamp(nums[3] > 1.0 ? nums[3] / 255.0 : nums[3], 0.0, 1.0);
	return true;
}

/// `rgb(r,g,b)` do Aegisub (sem alfa) para as opções de cor.
inline std::string ToAegisub(Rgba c) {
	char b[48];
	snprintf(b, sizeof(b), "rgb(%d, %d, %d)", c.r, c.g, c.b);
	return b;
}

/// CSS para o renderer.
inline std::string ToCss(Rgba c) {
	char b[64];
	if (c.a >= 0.9995) snprintf(b, sizeof(b), "#%02x%02x%02x", c.r, c.g, c.b);
	else snprintf(b, sizeof(b), "rgba(%d,%d,%d,%.3g)", c.r, c.g, c.b, c.a);
	return b;
}

/// `fg` (com seu alfa) sobre `bg`; o resultado é opaco.
inline Rgba Blend(Rgba fg, Rgba bg) {
	auto mix = [&](int f, int b) { return detail::clamp255(f * fg.a + b * (1.0 - fg.a)); };
	return {mix(fg.r, bg.r), mix(fg.g, bg.g), mix(fg.b, bg.b), 1.0};
}

/// Clareia (f > 0) ou escurece (f < 0) em direção ao branco ou preto.
inline Rgba Shade(Rgba c, double f) {
	auto go = [&](int v) { return detail::clamp255(f >= 0 ? v + (255 - v) * f : v * (1.0 + f)); };
	return {go(c.r), go(c.g), go(c.b), c.a};
}

/// Cores da interface (bloco `ui` do tema).
struct UiColors {
	Rgba window, surface, surface2, text, text2, border, accent;
	bool operator==(UiColors const&) const = default;
};

inline UiColors DefaultUi(bool dark) {
	if (dark)
		return {{0x1b, 0x1b, 0x1d}, {0x23, 0x23, 0x26}, {0x2a, 0x2a, 0x2e}, {0xe8, 0xe8, 0xea}, {0x9a, 0x9a, 0xa2}, {255, 255, 255, 0.09}, {0x4c, 0x8d, 0xff}};
	return {{0xf3, 0xf3, 0xf5}, {0xff, 0xff, 0xff}, {0xe9, 0xe9, 0xed}, {0x1c, 0x1c, 0x1e}, {0x6a, 0x6a, 0x72}, {0, 0, 0, 0.12}, {0x4c, 0x8d, 0xff}};
}

/// Valor de uma opção de cor do tema (o tipo vem do JSON).
struct Value {
	enum Kind { String, Int, Double, Bool } kind = String;
	std::string s;
	int64_t i = 0;
	double d = 0;
	bool b = false;
};

struct Theme {
	std::string id;     ///< nome do arquivo sem extensão
	std::string name;   ///< nome para mostrar
	bool dark = false;  ///< liga o modo escuro dos controles nativos
	UiColors ui;
	/// caminho da opção sem o prefixo `Colour/` -> valor
	std::vector<std::pair<std::string, Value>> colour;
};

/// Lê o JSON de um tema. Em caso de erro devolve false e explica em `err`.
inline bool ParseTheme(std::string_view text, Theme &out, std::string &err) {
	json::UnknownElement root;
	try {
		std::istringstream in{std::string(text)};
		json::Reader::Read(root, in);
	}
	catch (json::Exception const& e) { err = std::string("JSON inválido: ") + e.what(); return false; }
	catch (std::exception const& e) { err = std::string("JSON inválido: ") + e.what(); return false; }

	try {
		json::Object const& o = root;
		Theme t;
		if (auto it = o.find("name"); it != o.end()) t.name = static_cast<json::String const&>(it->second);
		if (auto it = o.find("dark"); it != o.end()) t.dark = static_cast<json::Boolean const&>(it->second);
		t.ui = DefaultUi(t.dark);
		if (auto it = o.find("ui"); it != o.end()) {
			json::Object const& ui = it->second;
			struct Field { const char *key; Rgba UiColors::*member; };
			static const Field fields[] = {
				{"window", &UiColors::window}, {"surface", &UiColors::surface}, {"surface2", &UiColors::surface2},
				{"text", &UiColors::text}, {"text2", &UiColors::text2}, {"border", &UiColors::border}, {"accent", &UiColors::accent}};
			for (auto const& f : fields) {
				auto c = ui.find(f.key);
				if (c == ui.end()) continue;
				Rgba parsed;
				if (!ParseColor(static_cast<json::String const&>(c->second), parsed)) { err = std::string("cor inválida em ui.") + f.key; return false; }
				t.ui.*(f.member) = parsed;
			}
		}
		if (auto it = o.find("colour"); it != o.end()) {
			json::Object const& col = it->second;
			for (auto const& [key, el] : col) {
				Value v;
				try { v.s = static_cast<json::String const&>(el); v.kind = Value::String; }
				catch (json::Exception const&) {
					try { v.b = static_cast<json::Boolean const&>(el); v.kind = Value::Bool; }
					catch (json::Exception const&) {
						try { v.i = static_cast<json::Integer const&>(el); v.kind = Value::Int; }
						catch (json::Exception const&) {
							v.d = static_cast<json::Double const&>(el); v.kind = Value::Double;
						}
					}
				}
				t.colour.emplace_back(key, std::move(v));
			}
		}
		out = std::move(t);
		return true;
	}
	catch (json::Exception const& e) { err = std::string("estrutura inválida: ") + e.what(); return false; }
}

/// Grava um valor do bloco `colour` na opção `Colour/<key>`, convertendo para o tipo da opção.
/// Devolve false (com a razão em `err`) se a opção não existe ou o tipo não combina.
inline bool SetColourOption(agi::Options &opts, std::string const& key, Value const& v, std::string &err) {
	try {
		agi::OptionValue *o = opts.Get("Colour/" + key);
		switch (o->GetType()) {
		case agi::OptionType::Color:
			if (v.kind != Value::String) break;
			o->SetColor(agi::Color(v.s));
			return true;
		case agi::OptionType::String:
			if (v.kind != Value::String) break;
			o->SetString(v.s);
			return true;
		case agi::OptionType::Bool:
			if (v.kind != Value::Bool) break;
			o->SetBool(v.b);
			return true;
		case agi::OptionType::Double:
			if (v.kind == Value::Int) o->SetDouble(static_cast<double>(v.i));
			else if (v.kind == Value::Double) o->SetDouble(v.d);
			else break;
			return true;
		case agi::OptionType::Int:
			if (v.kind == Value::Int) o->SetInt(v.i);
			else if (v.kind == Value::Double) o->SetInt(static_cast<int64_t>(v.d));
			else break;
			return true;
		default: break;
		}
		err = "tipo incompatível em Colour/" + key;
	}
	catch (agi::Exception const& e) { err = "Colour/" + key + ": " + e.GetMessage(); }
	return false;
}

/// Volta ao padrão as opções de `reset_keys` (sem o prefixo `Colour/`) e grava as do tema.
/// Devolve as mensagens de erro (vazio = tudo certo); chave desconhecida não impede o resto.
inline std::vector<std::string> ApplyColours(agi::Options &opts, Theme const& t, std::vector<std::string> const& reset_keys) {
	std::vector<std::string> errors;
	for (auto const& k : reset_keys) {
		try { opts.Get("Colour/" + k)->Reset(); }
		catch (agi::Exception const& e) { errors.push_back("Colour/" + k + ": " + e.GetMessage()); }
	}
	for (auto const& [k, v] : t.colour) {
		std::string err;
		if (!SetColourOption(opts, k, v, err)) errors.push_back(err);
	}
	return errors;
}

/// Opção `Tensho/Theme` -> id do tema. "sistema" (ou vazio) segue o Windows.
inline std::string ResolveThemeId(std::string_view option, bool apps_use_light) {
	std::string_view o = detail::trim(option);
	if (o.empty() || o == "sistema") return apps_use_light ? "tensho-claro" : "tensho-escuro";
	return std::string(o);
}

}
