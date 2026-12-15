// Tensho Edition: busca fuzzy da paleta de comandos (2.2). Parte pura (sem wxWidgets), testada em
// tests/tests/tensho_palette.cpp. Casa por subsequência, sem diferenciar acento nem caixa, e pontua começo de
// palavra, letras seguidas e começo do nome.

#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tensho::palette {

/// UTF-8 -> pontos de código (bytes inválidos viram U+FFFD) e de volta.
std::u32string DecodeUtf8(std::string_view s);
std::string EncodeUtf8(std::u32string_view s);

/// Minúscula e sem acento (latim); um ponto de código vira exatamente um.
char32_t FoldChar(char32_t c);
std::u32string Fold(std::string_view utf8);

struct FieldMatch {
	bool ok = false;
	int score = 0;
	std::vector<int> pos;   ///< índices (pontos de código) das letras casadas no campo
};

/// Melhor alinhamento de `needle` como subsequência de `hay` (os dois já passados por Fold).
FieldMatch MatchField(std::u32string_view hay, std::u32string_view needle);

/// Um comando candidato. `boost` soma à pontuação (usado para os comandos do Tensho).
struct Candidate {
	std::string name;      ///< nome exibido (traduzido, sem '&')
	std::string name_en;   ///< nome original em inglês (pode ser igual a `name`)
	std::string id;        ///< nome interno (ex.: video/play)
	std::string help;
	int boost = 0;
};

struct Ranked {
	size_t index = 0;
	int score = 0;
	std::vector<int> name_pos;   ///< letras casadas em `name`, para destacar (vazio se casou por outro campo)
};

/// Candidatos que casam com `query`, do melhor para o pior. Consulta vazia devolve todos na ordem original.
std::vector<Ranked> Rank(std::vector<Candidate> const& items, std::string_view query);

/// Quebra `utf8` em trechos alternando casado/não casado, conforme `pos` (índices em pontos de código).
std::vector<std::pair<std::string, bool>> Segments(std::string_view utf8, std::vector<int> const& pos);

}
