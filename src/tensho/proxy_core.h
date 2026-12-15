// Tensho Edition: parte pura do comando "Criar cópia em 1080p" (etapa 2.5). Decide se a cópia vale a pena e
// reconhece o arquivo de uma cópia pelo nome/pasta. Sem wx, para ser testada (tests/tests/tensho_proxy.cpp).

#pragma once

#include <algorithm>
#include <cctype>
#include <string>

namespace tensho::proxycopy {

constexpr int kTargetHeight = 1080;

enum class Verdict {
	NotNeeded,   ///< altura <= 1080 e codec leve (H.264): avisa e não faz nada
	Generate,    ///< gera a cópia
};

inline std::string Lower(std::string s) {
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return s;
}

/// H.264 é o único codec que navega leve sem cópia. AV1, HEVC, VP9 e o resto, mesmo em 1080p ou menos, podem gerar.
inline bool IsLightCodec(std::string const& codec) {
	std::string c = Lower(codec);
	return c == "h264" || c == "avc" || c == "avc1";
}

/// Só vídeos de até 1080 de altura precisam do codec para decidir; acima disso sempre gera.
inline bool NeedsProbe(int height) { return height > 0 && height <= kTargetHeight; }

inline Verdict Decide(int height, std::string const& codec) {
	if (height > 0 && height <= kTargetHeight && IsLightCodec(codec)) return Verdict::NotNeeded;
	return Verdict::Generate;
}

/// "nome-1080p-ab12cd34.mp4" dentro de uma pasta chamada "proxies" (a do companion, ver ProxyMaker.CopyPathFor).
inline bool LooksLikeCopy(std::string const& path) {
	std::string p = Lower(path);
	std::replace(p.begin(), p.end(), '\\', '/');
	size_t slash = p.rfind('/');
	if (slash == std::string::npos) return false;
	std::string name = p.substr(slash + 1);
	std::string dir = p.substr(0, slash);
	size_t d = dir.rfind('/');
	std::string leaf = d == std::string::npos ? dir : dir.substr(d + 1);
	if (leaf != "proxies") return false;
	if (name.size() < 4 || name.compare(name.size() - 4, 4, ".mp4") != 0) return false;
	// ...-<altura>p-<8 hex>.mp4
	std::string stem = name.substr(0, name.size() - 4);
	if (stem.size() < 10) return false;
	std::string hash = stem.substr(stem.size() - 8);
	if (!std::all_of(hash.begin(), hash.end(), [](unsigned char c) { return std::isxdigit(c) != 0; })) return false;
	if (stem[stem.size() - 9] != '-') return false;
	size_t p_pos = stem.rfind('p', stem.size() - 10);
	if (p_pos == std::string::npos || p_pos == 0 || stem[p_pos + 1] != '-') return false;
	size_t i = p_pos;
	while (i > 0 && std::isdigit(static_cast<unsigned char>(stem[i - 1]))) --i;
	return i < p_pos && i > 0 && stem[i - 1] == '-';
}

}
