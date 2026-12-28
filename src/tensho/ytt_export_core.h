// Tensho Edition: parte pura do "Exportar YTT" (2.14): linha de comando do companion e leitura da resposta JSON.
// Testada em tests/tests/tensho_ytt_export.cpp.

#pragma once

#include <string>
#include <string_view>

namespace tensho::yttexport {

struct Reply {
	bool ok = false;
	bool cancelled = false;
	std::string path;    ///< .ytt gravado (UTF-8), se ok
	std::string error;
};

/// Primeira linha com JSON da saída do companion; campos `ok`, `cancelled`, `path` e `error` (strings simples, sem
/// escapes além de \\ \" \/ \n \t e \uXXXX do JSON).
inline std::string JsonString(std::string_view json, std::string_view key) {
	std::string pat = "\"" + std::string(key) + "\"";
	size_t k = json.find(pat);
	if (k == std::string_view::npos) return {};
	size_t colon = json.find(':', k + pat.size());
	if (colon == std::string_view::npos) return {};
	size_t q = json.find('"', colon);
	if (q == std::string_view::npos) return {};
	std::string out;
	for (size_t i = q + 1; i < json.size(); ++i) {
		char ch = json[i];
		if (ch == '"') return out;
		if (ch != '\\' || i + 1 >= json.size()) { out += ch; continue; }
		char n = json[++i];
		switch (n) {
			case 'n': out += '\n'; break;
			case 't': out += '\t'; break;
			case 'u':
				if (i + 4 < json.size()) {
					unsigned cp = static_cast<unsigned>(std::stoul(std::string(json.substr(i + 1, 4)), nullptr, 16));
					i += 4;
					if (cp < 0x80) out += static_cast<char>(cp);
					else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
					else { out += static_cast<char>(0xE0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
				}
				break;
			default: out += n; break;   // \\ \" \/
		}
	}
	return out;
}

inline bool JsonBool(std::string_view json, std::string_view key) {
	std::string pat = "\"" + std::string(key) + "\"";
	size_t k = json.find(pat);
	if (k == std::string_view::npos) return false;
	size_t colon = json.find(':', k + pat.size());
	if (colon == std::string_view::npos) return false;
	size_t v = json.find_first_not_of(" \t", colon + 1);
	return v != std::string_view::npos && json.substr(v, 4) == "true";
}

inline Reply ParseReply(std::string_view output) {
	Reply r;
	size_t brace = output.find('{');
	if (brace == std::string_view::npos) { r.error = "no answer from the export window"; return r; }
	std::string_view json = output.substr(brace);
	r.ok = JsonBool(json, "ok");
	r.cancelled = JsonBool(json, "cancelled");
	r.path = JsonString(json, "path");
	r.error = JsonString(json, "error");
	return r;
}

/// Argumentos do companion (sem o exe), com aspas para o CreateProcess do Windows.
inline std::wstring Quote(std::wstring const& s) {
	std::wstring out = L"\"";
	size_t backslashes = 0;
	for (wchar_t ch : s) {
		if (ch == L'\\') { ++backslashes; out += ch; continue; }
		if (ch == L'"') { out.append(backslashes, L'\\'); out += L"\\\""; }
		else out += ch;
		backslashes = 0;
	}
	out.append(backslashes, L'\\');   // barras no fim, antes da aspa de fechamento
	out += L'"';
	return out;
}

inline std::wstring Arguments(std::wstring const& ass_path, bool portuguese, bool dark) {
	std::wstring a = L"--export-ytt " + Quote(ass_path) + L" --lang " + (portuguese ? L"pt" : L"en");
	if (dark) a += L" --theme dark";
	return a;
}

/// Janela "Legendas do YouTube"; `ass_path` vazio abre sem legenda atual.
inline std::wstring YouTubeArguments(std::wstring const& ass_path, bool portuguese, bool dark) {
	std::wstring a = L"--youtube";
	if (!ass_path.empty()) a += L" " + Quote(ass_path);
	a += portuguese ? L" --lang pt" : L" --lang en";
	if (dark) a += L" --theme dark";
	return a;
}

}
