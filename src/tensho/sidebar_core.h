// Tensho Edition: parte pura (sem wxWidgets) do painel lateral (2.4): tabela de ferramentas e ícones, formato da
// chave de licença, leitura/gravação do tensho_global.conf, montagem das seções e a migração `tensho-2`
// (Alt-1..9 -> tensho/favorite/N e semente dos favoritos). Testada em tests/tests/tensho_sidebar.cpp.

#pragma once

#include <libaegisub/hotkey.h>

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tensho::sidebar {

/// Prefixo dos comandos das macros do loader TenshoScripts (o resto é o nome fixo, em inglês, da macro).
inline constexpr std::string_view kToolPrefix = "automation/lua/TenshoScripts/TenshoScripts/";

struct ToolDef {
	const char *macro;   ///< nome fixo da macro (resto do id do comando)
	const char *icon;    ///< ícone Tabler (src/tensho/icons)
	bool paid;           ///< ferramenta exclusiva (precisa de chave)
};

/// Ferramentas conhecidas, na ordem do loader (as pagas por último). Ferramenta que vier depois usa kGenericIcon.
inline const ToolDef kTools[] = {
	{"Fadeworks", "blur", false},
	{"Gradient", "color-filter", false},
	{"Flashes", "bolt", false},
	{"Transform", "transform", false},
	{"Text and Font FX", "typography", false},
	{"Counter", "123", false},
	{"Shake", "device-mobile-vibration", false},
	{"Color Tracker", "color-picker", false},
	{"YtktFade", "brightness-half", false},
	{"Split Lines", "cut", false},
	{"Fix Lines", "tool", false},
	{"Glitch", "wave-square", true},
	{"Karaoke FX", "microphone-2", true},
	{"Curves", "vector-bezier", true},
	{"Rainbow Wave", "rainbow", true},
	{"Translator", "language", true},
};
inline constexpr const char *kGenericIcon = "puzzle";

/// As nove macros do preset antigo de Alt-1..9, em ordem.
inline constexpr const char *kAltMacros[9] = {"Fadeworks", "Glitch", "Karaoke FX", "Rainbow Wave", "Shake", "Transform",
                                              "Text and Font FX", "Split Lines", "Fix Lines"};

inline const ToolDef *FindTool(std::string_view macro) {
	for (auto const& t : kTools) if (macro == t.macro) return &t;
	return nullptr;
}

/// Nome da macro se `id` é um comando do loader (senão, vazio).
inline std::string_view ToolMacro(std::string_view id) {
	if (id.size() <= kToolPrefix.size() || id.substr(0, kToolPrefix.size()) != kToolPrefix) return {};
	return id.substr(kToolPrefix.size());
}

inline std::string ToolId(std::string_view macro) { return std::string(kToolPrefix) + std::string(macro); }

inline bool IsPaidId(std::string_view id) {
	auto m = ToolMacro(id);
	auto t = m.empty() ? nullptr : FindTool(m);
	return t && t->paid;
}

inline const char *IconOfId(std::string_view id) {
	auto m = ToolMacro(id);
	auto t = m.empty() ? nullptr : FindTool(m);
	return t ? t->icon : nullptr;
}

// ---- chave de licença ----

inline std::string Trim(std::string_view s) {
	size_t a = 0, b = s.size();
	while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
	while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
	return std::string(s.substr(a, b - a));
}

/// `TS-XXXX-XXXX-XXXX-XXXX`, com X letra maiúscula ou dígito.
inline bool IsValidKey(std::string_view k) {
	if (k.size() != 22 || k.substr(0, 3) != "TS-") return false;
	for (size_t i = 3; i < k.size(); ++i) {
		bool dash = (i - 3) % 5 == 4;
		char c = k[i];
		if (dash) { if (c != '-') return false; }
		else if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
	}
	return true;
}

/// "TS-ABCD-…-WXYZ" (primeiro e último grupos; o resto fica oculto). Em UTF-8.
inline std::string MaskKey(std::string_view k) {
	if (!IsValidKey(k)) return std::string(k.empty() ? "" : "TS-\xE2\x80\xA6");
	return std::string(k.substr(0, 7)) + "-\xE2\x80\xA6-" + std::string(k.substr(18, 4));
}

// ---- tensho_global.conf (linhas `chave:valor`) ----

inline constexpr std::string_view kLicenseConfKey = "license_key";

namespace detail {
/// Linhas com o fim de linha de cada uma (o último pode não ter).
inline std::vector<std::string> Lines(std::string_view s) {
	std::vector<std::string> out;
	size_t i = 0;
	while (i < s.size()) {
		size_t n = s.find('\n', i);
		if (n == std::string_view::npos) { out.emplace_back(s.substr(i)); break; }
		out.emplace_back(s.substr(i, n - i + 1));
		i = n + 1;
	}
	return out;
}
inline std::string_view Body(std::string_view line) {
	while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.remove_suffix(1);
	return line;
}
inline bool HasKey(std::string_view line, std::string_view key) {
	auto b = Body(line);
	return b.size() > key.size() && b.substr(0, key.size()) == key && b[key.size()] == ':';
}
/// Fim de linha que o arquivo já usa (o primeiro que aparecer); o loader escreve CRLF no Windows.
inline std::string Eol(std::string_view s) {
	size_t n = s.find('\n');
	if (n == std::string_view::npos) return "\r\n";
	return n > 0 && s[n - 1] == '\r' ? "\r\n" : "\n";
}
}

/// Valor da chave `key` (última ocorrência), ou nada.
inline std::optional<std::string> ConfGet(std::string_view content, std::string_view key) {
	std::optional<std::string> r;
	for (auto const& l : detail::Lines(content))
		if (detail::HasKey(l, key)) r = std::string(detail::Body(l).substr(key.size() + 1));
	return r;
}

/// Troca a linha `key:` por `key:value` ou a acrescenta no fim; as outras linhas, o fim de linha e a codificação
/// (BOM incluído) ficam intactos.
inline std::string ConfSet(std::string_view content, std::string_view key, std::string_view value) {
	std::string eol = detail::Eol(content);
	std::string out;
	bool done = false;
	for (auto const& l : detail::Lines(content)) {
		if (detail::HasKey(l, key)) {
			if (done) continue;   // duplicatas somem
			done = true;
			std::string_view tail = std::string_view(l).substr(detail::Body(l).size());
			out += std::string(key) + ":" + std::string(value) + std::string(tail);
		}
		else out += l;
	}
	if (!done) {
		if (!out.empty() && out.back() != '\n') out += eol;
		out += std::string(key) + ":" + std::string(value) + eol;
	}
	return out;
}

/// Tira as linhas `key:`.
inline std::string ConfRemove(std::string_view content, std::string_view key) {
	std::string out;
	for (auto const& l : detail::Lines(content))
		if (!detail::HasKey(l, key)) out += l;
	return out;
}

// ---- Configurações do TenshoScripts (2.6): as mesmas chaves que o loader lê de tensho_global.conf ----

inline constexpr std::string_view kLangConfKey = "lang";               // "pt" | "en" (padrão do loader: "en")
inline constexpr std::string_view kAlpha100ConfKey = "alpha_100";      // true | false (padrão: false)
inline constexpr std::string_view kAutoUpdateConfKey = "auto_update";  // true | false (padrão: true)

/// Valor booleano de `key` no loader: "true" liga, "false" desliga; sem a linha (ou outro texto), `fallback`.
inline bool ConfBool(std::string_view content, std::string_view key, bool fallback) {
	auto v = ConfGet(content, key);
	if (!v) return fallback;
	std::string t = Trim(*v);
	if (t == "true") return true;
	if (t == "false") return false;
	return fallback;
}

/// Idioma do loader: "pt" ou "en" (qualquer outra coisa ou ausência é "en", como no loader).
inline std::string ConfLang(std::string_view content) {
	auto v = ConfGet(content, kLangConfKey);
	return v && Trim(*v) == "pt" ? "pt" : "en";
}

inline const char *BoolText(bool b) { return b ? "true" : "false"; }

// ---- seções ----

struct Sections {
	std::vector<std::string> favorites;   ///< ids, na ordem da lista (só os que existem)
	std::vector<std::string> tools;       ///< ferramentas livres que não são favoritas
	std::vector<std::string> exclusive;   ///< ferramentas pagas que não são favoritas
};

/// `favorite_ids`: opção Tensho/Favorites. `exists`: o comando está registrado? `tool_ids`: todos os comandos do
/// loader registrados. Favoritos sem comando somem; repetidos contam uma vez.
/// O menu mestre do loader ("-TenshoScripts", o dropdown antigo com o botao Voltar) nao entra no painel:
/// as ferramentas ja estao listadas uma a uma. Continua na paleta e no menu Automacao.
inline bool IsMasterMenu(std::string_view id) {
	constexpr std::string_view prefix = "automation/lua/TenshoScripts/";
	if (id.size() <= prefix.size() || id.substr(0, prefix.size()) != prefix) return false;
	auto rest = id.substr(prefix.size());
	return rest.find('/') == std::string_view::npos && !rest.empty() && rest[0] == '-';
}

inline Sections BuildLayout(std::vector<std::string> const& favorite_ids, std::function<bool(std::string const&)> const& exists,
                          std::vector<std::string> const& tool_ids) {
	Sections out;
	for (auto const& id : favorite_ids) {
		if (id.empty() || IsMasterMenu(id) || std::find(out.favorites.begin(), out.favorites.end(), id) != out.favorites.end()) continue;
		if (exists(id)) out.favorites.push_back(id);
	}
	// ordem do loader; as desconhecidas depois, na ordem recebida
	auto rank = [](std::string const& id) {
		auto m = ToolMacro(id);
		for (size_t i = 0; i < std::size(kTools); ++i) if (m == kTools[i].macro) return i;
		return std::size(kTools);
	};
	std::vector<std::string> sorted = tool_ids;
	std::stable_sort(sorted.begin(), sorted.end(), [&](auto const& a, auto const& b) { return rank(a) < rank(b); });
	for (auto const& id : sorted) {
		if (ToolMacro(id).empty() || std::find(out.favorites.begin(), out.favorites.end(), id) != out.favorites.end()) continue;
		(IsPaidId(id) ? out.exclusive : out.tools).push_back(id);
	}
	return out;
}

// ---- migração tensho-2 ----

/// Semente dos favoritos: as nove macros em ordem de Alt-1..9 e, depois, os que já existiam (sem repetir). Assim
/// o Alt-N continua abrindo o mesmo de antes. Idempotente.
inline std::vector<std::string> SeedFavorites(std::vector<std::string> const& current) {
	std::vector<std::string> out;
	for (auto const* m : kAltMacros) out.push_back(ToolId(m));
	for (auto const& id : current)
		if (!id.empty() && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
	return out;
}

/// Troca cada Alt-N que ainda aponta para a macro do preset antigo por `tensho/favorite/N`, no mesmo contexto.
/// Quem o usuário mudou fica como está. Devolve quantos trocou.
inline int MigrateAltHotkeys(agi::hotkey::Hotkey::HotkeyMap& map) {
	agi::hotkey::Hotkey::HotkeyMap out;
	int swapped = 0;
	for (auto const& [name, combo] : map) {
		bool done = false;
		for (int n = 1; n <= 9 && !done; ++n) {
			if (name == ToolId(kAltMacros[n - 1]) && combo.Str() == "Alt-" + std::to_string(n)) {
				std::string cmd = "tensho/favorite/" + std::to_string(n);
				out.insert(std::make_pair(cmd, agi::hotkey::Combo(combo.Context(), cmd, combo.Str())));
				done = true;
				++swapped;
			}
		}
		if (!done) out.insert(std::make_pair(name, combo));
	}
	map = std::move(out);
	return swapped;
}

}
