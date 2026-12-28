// Tensho Edition: parte pura do botão "Atualizar" da barra (update_button.h): respostas do companion, notas e argumentos.
// Testada em tests/tests/tensho_update.cpp.

#pragma once

#include "json_lite.h"

#include <cmath>
#include <string>
#include <string_view>

namespace tensho::update {

enum class Kind { None, Full, Scripts, Manual };

/// Uma linha do `--update-check` ou do `--update-download` (companion/Service/UpdateMode.cs).
struct Message {
	Kind kind = Kind::None;
	std::string version;   ///< versão nova, em `--update-check`
	std::string notes;
	int percent = -1;      ///< andamento do download, -1 se a linha não é de progresso
	std::string setup;     ///< instalador baixado e conferido
	std::string sha256;
	std::string applied;   ///< versão dos scripts já copiados
	std::string error;
};

inline bool Parse(std::string_view line, Message &out) {
	json::Object o;
	if (!json::parse_object(line, o)) return false;
	auto text = [&](const char *key) {
		auto it = o.find(key);
		return it == o.end() ? std::string() : it->second.str;
	};
	out = {};
	std::string kind = text("kind");
	out.kind = kind == "full" ? Kind::Full : kind == "scripts" ? Kind::Scripts : kind == "manual" ? Kind::Manual : Kind::None;
	out.version = text("version");
	if (out.version.empty()) out.kind = Kind::None;
	out.notes = text("notes");
	out.setup = text("setup");
	out.sha256 = text("sha256");
	out.applied = text("applied");
	out.error = text("error");
	if (auto it = o.find("progress"); it != o.end() && it->second.kind == json::Value::Number)
		out.percent = static_cast<int>(std::lround(it->second.num * 100));
	return true;
}

/// As notas da versão como texto simples para a caixa de diálogo: sem o negrito do markdown e com no máximo `max_lines` linhas.
inline std::string PlainNotes(std::string_view notes, int max_lines) {
	std::string out;
	int lines = 1;
	for (size_t i = 0; i < notes.size(); ++i) {
		char c = notes[i];
		if (c == '\r' || c == '`') continue;
		if (c == '*' && i + 1 < notes.size() && notes[i + 1] == '*') { ++i; continue; }
		if (c == '\n' && ++lines > max_lines) {
			while (!out.empty() && out.back() == '\n') out.pop_back();
			return out + "\n...";
		}
		out += c;
	}
	while (!out.empty() && out.back() == '\n') out.pop_back();
	return out;
}

/// Argumentos do `--update-install`: espera este processo fechar, instala e reabre a legenda `open` (vazio: nenhuma).
inline std::wstring InstallArguments(std::wstring const& setup, std::wstring const& sha256, unsigned long pid, std::wstring const& open, bool portuguese) {
	std::wstring a = L"--update-install \"" + setup + L"\" --sha256 " + sha256 + L" --wait-pid " + std::to_wstring(pid)
		+ (portuguese ? L" --lang pt" : L" --lang en");
	if (!open.empty()) a += L" --open \"" + open + L"\"";
	return a;
}

}
