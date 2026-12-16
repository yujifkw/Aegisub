// Tensho Edition: parte pura da API Lua `tensho.ui` (src/tensho/lua_ui.cpp). Converte o diálogo do Automation 4
// (a mesma tabela de `aegisub.dialog.display`) em JSON para a janela HTML e a resposta da janela de volta nos
// tipos exatos que o auto4_lua_dialog.cpp devolve. Sem wx e sem Lua, para poder ser testada.

#pragma once

#include "json_tree.h"

#include <libaegisub/color.h>

#include <algorithm>
#include <cfloat>
#include <climits>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace tensho::luaui {

/// Um controle do diálogo, já com os padrões que o auto4_lua_dialog.cpp aplica.
struct Control {
	std::string cls;     ///< classe em minúsculas (label, edit, intedit, floatedit, textbox, dropdown, checkbox, color, coloralpha, alpha)
	std::string name, hint, label;
	std::string text;    ///< edit/textbox/alpha/dropdown: texto; color/coloralpha: cor como veio
	double value = 0;    ///< intedit/floatedit
	double min = 0, max = 0, step = 0;
	bool flag = false;   ///< checkbox
	std::vector<std::string> items;
	int x = 0, y = 0, w = 1, h = 1;

	bool IsColor() const { return cls == "color" || cls == "coloralpha"; }
	bool HasAlpha() const { return cls == "coloralpha"; }
	/// Controles que devolvem valor (label devolve nil).
	bool HasValue() const { return cls != "label"; }
};

struct Button {
	std::string label;
	std::string id;   ///< "ok", "yes", "save", "apply", "close", "no", "cancel", "help", "context_help" ou vazio
	std::string caption; ///< texto mostrado, se diferente do rótulo devolvido (botões padrão OK/Cancelar têm rótulo vazio)
};

struct Model {
	std::vector<Control> controls;
	std::vector<Button> buttons;
	bool use_buttons = true;
};

inline bool KnownClass(std::string const& c) {
	static const char *k[] = {"label", "edit", "intedit", "floatedit", "textbox", "dropdown", "checkbox", "color", "coloralpha", "alpha"};
	return std::any_of(std::begin(k), std::end(k), [&](const char *s) { return c == s; });
}

/// Aplica os mesmos padrões do Aegisub (limites do intedit e do floatedit). Chamar depois de preencher os campos.
/// `has_min`/`has_max` dizem se a tabela Lua trouxe `min`/`max` (senão valem os extremos).
inline void ApplyDefaults(Control &c, bool has_min, bool has_max) {
	if (c.cls == "intedit") {
		double mn = has_min ? c.min : static_cast<double>(INT_MIN);
		double mx = has_max ? c.max : static_cast<double>(INT_MAX);
		if (mn >= mx) { mn = INT_MIN; mx = INT_MAX; }
		c.min = mn;
		c.max = mx;
		c.value = std::trunc(c.value);
	}
	else if (c.cls == "floatedit") {
		double mn = has_min ? c.min : -DBL_MAX;
		double mx = has_max ? c.max : DBL_MAX;
		if (mn >= mx) { mn = -DBL_MAX; mx = DBL_MAX; }
		if (c.step != 0.0) {
			mn = mn == -DBL_MAX ? 0.0 : mn;
			mx = mx == DBL_MAX ? 100.0 : mx;
		}
		c.min = mn;
		c.max = mx;
	}
}

/// Cor (formatos do Aegisub: &H..., #RGB, rgb(...)) como "#RRGGBB" mais o alfa cru (0 = opaco, como no ASS).
inline void ColorParts(std::string const& s, std::string &hex, int &alpha) {
	agi::Color col(s);
	hex = col.GetHexFormatted(false);
	alpha = col.a;
}

/// Estado do diálogo como JSON para o kit (kit.js). Limites infinitos viram null.
/// `preview` liga a previa em loop (a ferramenta passou uma funcao de previa); `extra` sao membros JSON crus acrescentados
/// ao objeto (ex.: "styles":{...}), ja formatados pelo chamador.
inline std::string ToJson(Model const& m, std::string const& title, std::string const& layout = {}, bool preview = false, std::string const& extra = {}) {
	using json::quote;
	std::string o = "{\"title\":" + quote(title) + (layout.empty() ? "" : ",\"layout\":" + quote(layout)) + ",\"controls\":[";
	bool first = true;
	for (auto const& c : m.controls) {
		if (!first) o += ',';
		first = false;
		o += "{\"cls\":" + quote(c.cls) + ",\"name\":" + quote(c.name) + ",\"label\":" + quote(c.label) + ",\"hint\":" + quote(c.hint);
		o += ",\"x\":" + std::to_string(c.x) + ",\"y\":" + std::to_string(c.y) + ",\"w\":" + std::to_string(std::max(1, c.w)) + ",\"h\":" + std::to_string(std::max(1, c.h));
		if (c.cls == "intedit" || c.cls == "floatedit") {
			o += ",\"value\":" + json::number(c.value);
			if (c.cls == "intedit") o += ",\"min\":" + (c.min <= INT_MIN ? std::string("null") : json::number(c.min)) + ",\"max\":" + (c.max >= INT_MAX ? std::string("null") : json::number(c.max));
			else o += ",\"min\":" + (c.min <= -DBL_MAX ? std::string("null") : json::number(c.min)) + ",\"max\":" + (c.max >= DBL_MAX ? std::string("null") : json::number(c.max)) + ",\"step\":" + json::number(c.step);
		}
		else if (c.cls == "checkbox") o += std::string(",\"value\":") + (c.flag ? "true" : "false");
		else if (c.IsColor()) {
			std::string hex;
			int a = 0;
			ColorParts(c.text, hex, a);
			o += ",\"value\":" + quote(hex) + ",\"alpha\":" + std::to_string(a) + ",\"hasAlpha\":" + (c.HasAlpha() ? "true" : "false");
		}
		else if (c.cls == "dropdown") {
			o += ",\"value\":" + quote(c.text) + ",\"items\":[";
			bool f2 = true;
			for (auto const& it : c.items) { if (!f2) o += ','; f2 = false; o += quote(it); }
			o += "]";
		}
		else if (c.HasValue()) o += ",\"value\":" + quote(c.text);
		o += "}";
	}
	o += "],\"buttons\":[";
	first = true;
	for (auto const& b : m.buttons) {
		if (!first) o += ',';
		first = false;
		o += "{\"label\":" + quote(b.label) + ",\"caption\":" + quote(b.caption.empty() ? b.label : b.caption) + ",\"id\":" + quote(b.id) + "}";
	}
	o += "]";
	if (preview) o += ",\"preview\":true";
	if (!extra.empty()) o += "," + extra;
	o += "}";
	return o;
}

/// Um valor devolvido ao Lua.
struct Out {
	enum Kind { Nil, String, Integer, Number, Bool } kind = Nil;
	std::string str;
	double num = 0;
	bool b = false;
};

struct Result {
	bool cancelled = true;   ///< true: o primeiro retorno do Lua é `false`
	int button = -1;         ///< índice em Model::buttons, ou -1
	std::vector<Out> values; ///< um por controle, na ordem de Model::controls
};

namespace detail {
inline int HexVal(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

inline bool ParseHexColor(std::string const& s, agi::Color &out) {
	if (s.size() != 7 && s.size() != 9) return false;
	if (s[0] != '#') return false;
	int v[8] = {0};
	for (size_t i = 1; i < s.size(); ++i) {
		v[i - 1] = HexVal(s[i]);
		if (v[i - 1] < 0) return false;
	}
	out.r = static_cast<unsigned char>(v[0] * 16 + v[1]);
	out.g = static_cast<unsigned char>(v[2] * 16 + v[3]);
	out.b = static_cast<unsigned char>(v[4] * 16 + v[5]);
	out.a = s.size() == 9 ? static_cast<unsigned char>(v[6] * 16 + v[7]) : 0;
	return true;
}
}

/// Valor inicial de cada controle (o que o Aegisub devolve se o usuário só apertar o botão sem mexer).
inline Out InitialValue(Control const& c) {
	Out o;
	if (c.cls == "label") return o;
	if (c.cls == "intedit") { o.kind = Out::Integer; o.num = std::clamp(std::trunc(c.value), c.min, c.max); return o; }
	if (c.cls == "floatedit") { o.kind = Out::Number; o.num = std::clamp(c.value, c.min, c.max); return o; }
	if (c.cls == "checkbox") { o.kind = Out::Bool; o.b = c.flag; return o; }
	o.kind = Out::String;
	if (c.IsColor()) o.str = agi::Color(c.text).GetHexFormatted(c.HasAlpha());
	else o.str = c.text;
	return o;
}

/// Lê a mensagem `{type:"submit", button:N, values:{nome: valor}}` (ou `cancel`) enviada pela janela e a converte
/// nos tipos do Aegisub: label = nil, edit/textbox/alpha/dropdown = string, intedit = inteiro, floatedit = número,
/// checkbox = booleano, color/coloralpha = "#RRGGBB" / "#RRGGBBAA".
/// Valores ausentes ou do tipo errado ficam com o valor inicial do controle.
inline Result ReadResult(Model const& m, json::Node const& msg) {
	Result r;
	r.values.reserve(m.controls.size());
	json::Node const *vals = msg.Get("values");
	for (auto const& c : m.controls) {
		Out o = InitialValue(c);
		json::Node const *v = (vals && vals->kind == json::Node::Object && c.HasValue()) ? vals->Get(c.name) : nullptr;
		if (v) {
			if (c.cls == "intedit" && v->kind == json::Node::Number) { o.num = std::clamp(std::trunc(v->num), c.min, c.max); }
			else if (c.cls == "intedit" && v->kind == json::Node::String) { o.num = std::clamp(std::trunc(atof(v->str.c_str())), c.min, c.max); }
			else if (c.cls == "floatedit" && v->kind == json::Node::Number) { o.num = std::clamp(v->num, c.min, c.max); }
			else if (c.cls == "floatedit" && v->kind == json::Node::String) { o.num = std::clamp(atof(v->str.c_str()), c.min, c.max); }
			else if (c.cls == "checkbox" && v->kind == json::Node::Bool) { o.b = v->b; }
			else if (c.IsColor() && v->kind == json::Node::String) {
				agi::Color col;
				if (detail::ParseHexColor(v->str, col)) {
					if (!c.HasAlpha()) col.a = 0;
					o.str = col.GetHexFormatted(c.HasAlpha());
				}
			}
			else if (c.cls != "intedit" && c.cls != "floatedit" && c.cls != "checkbox" && !c.IsColor() && v->kind == json::Node::String) { o.str = v->str; }
		}
		r.values.push_back(std::move(o));
	}
	if (msg.Str("type") == "submit") {
		int b = static_cast<int>(msg.Num("button", -1));
		if (b >= 0 && b < static_cast<int>(m.buttons.size())) {
			r.button = b;
			// como no Aegisub: o botão "cancel" devolve false
			r.cancelled = m.buttons[b].id == "cancel";
		}
	}
	return r;
}

/// 2.11: o texto de uma linha tem tag de karaokê (\k, \kf, \ko ou \K, seguida de número) em algum bloco {...}?
/// Texto fora de chaves não conta (não é tag).
inline bool HasKaraokeTag(std::string const& text) {
	size_t i = 0;
	while (i < text.size()) {
		if (text[i] != '{') { ++i; continue; }
		size_t end = text.find('}', i + 1);
		if (end == std::string::npos) end = text.size();
		for (size_t k = i + 1; k + 1 < end; ++k) {
			if (text[k] != '\\') continue;
			size_t j = k + 1;
			char c = text[j];
			if (c != 'k' && c != 'K') continue;
			++j;
			if (c == 'k' && j < end && (text[j] == 'f' || text[j] == 'o')) ++j;
			while (j < end && text[j] == ' ') ++j;
			if (j < end && (std::isdigit(static_cast<unsigned char>(text[j])) || text[j] == '-' || text[j] == '.')) return true;
		}
		i = end + 1;
	}
	return false;
}

/// 2.11: quais das linhas `after` são novas ou foram alteradas em relação às `before` (assinaturas das linhas, na ordem)?
/// Cada linha de `before` casa com no máximo uma de `after` (uma cópia idêntica a mais conta como nova). Usado pela prévia
/// "só o que é novo" (Counter): a linha original, intacta, não aparece atrás do resultado.
inline std::vector<bool> NewOrChanged(std::vector<std::string> const& before, std::vector<std::string> const& after) {
	std::vector<bool> used(before.size(), false);
	std::vector<bool> out(after.size(), true);
	for (size_t i = 0; i < after.size(); ++i) {
		for (size_t j = 0; j < before.size(); ++j) {
			if (!used[j] && before[j] == after[i]) { used[j] = true; out[i] = false; break; }
		}
	}
	return out;
}

/// Resultado de fechar a janela sem botão (X ou falha): `false` e os valores iniciais.
inline Result CancelledResult(Model const& m) {
	Result r;
	for (auto const& c : m.controls) r.values.push_back(InitialValue(c));
	return r;
}

}
