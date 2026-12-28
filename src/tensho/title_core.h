// Tensho Edition: título da janela principal, "Projeto - Aegisub Tensho Edition vX.Y.Z". Parte pura.

#pragma once

#include <string>
#include <string_view>

namespace tensho::title {

/// "0.6.0-teste10" -> "0.6.0": o título mostra só os números. Vazio se não começa por um número.
inline std::string ShortVersion(std::string_view version) {
	size_t end = version.find_first_not_of("0123456789.");
	std::string out(version.substr(0, end));
	while (!out.empty() && out.back() == '.') out.pop_back();
	return out;
}

/// O que vem depois do nome do projeto. Sem versão conhecida (build solto, sem o instalador), só o nome do programa.
inline std::string AppName(std::string_view version) {
	std::string v = ShortVersion(version);
	return v.empty() ? "Aegisub Tensho Edition" : "Aegisub Tensho Edition v" + v;
}

}
