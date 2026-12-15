// Tensho Edition: JSON completo (árvore) para a ponte com as janelas HTML (tensho.ui). Diferente do json_lite.h
// (objetos planos, para o protocolo do companion), aceita objetos e listas aninhados.

#pragma once

#include "json_lite.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tensho::json {

struct Node {
	enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
	bool b = false;
	double num = 0;
	std::string str;
	std::vector<Node> items;                          ///< Array
	std::vector<std::pair<std::string, Node>> members; ///< Object (ordem de chegada)

	Node const *Get(std::string_view key) const {
		if (kind != Object) return nullptr;
		for (auto const& m : members) if (m.first == key) return &m.second;
		return nullptr;
	}
	std::string Str(std::string_view key, std::string def = {}) const {
		auto n = Get(key);
		return n && n->kind == String ? n->str : def;
	}
	double Num(std::string_view key, double def = 0) const {
		auto n = Get(key);
		return n && n->kind == Number ? n->num : def;
	}
	bool Flag(std::string_view key, bool def = false) const {
		auto n = Get(key);
		return n && n->kind == Bool ? n->b : def;
	}
};

namespace tree_detail {
struct Parser {
	std::string_view s;
	size_t i = 0;
	int depth = 0;

	void Ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i; }

	bool Lit(const char *w) {
		size_t n = std::char_traits<char>::length(w);
		if (s.compare(i, n, w) != 0) return false;
		i += n;
		return true;
	}

	static void Utf8(std::string &out, uint32_t cp) { json::detail::append_utf8(out, cp); }

	bool Hex4(uint32_t &v) {
		if (s.size() - i < 4) return false;
		v = 0;
		for (int k = 0; k < 4; ++k) {
			char c = s[i + k];
			v <<= 4;
			if (c >= '0' && c <= '9') v |= c - '0';
			else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
			else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
			else return false;
		}
		i += 4;
		return true;
	}

	bool String(std::string &out) {
		if (i >= s.size() || s[i] != '"') return false;
		++i;
		while (i < s.size()) {
			char c = s[i++];
			if (c == '"') return true;
			if (c != '\\') { out += c; continue; }
			if (i >= s.size()) return false;
			char e = s[i++];
			switch (e) {
				case '"': out += '"'; break;
				case '\\': out += '\\'; break;
				case '/': out += '/'; break;
				case 'b': out += '\b'; break;
				case 'f': out += '\f'; break;
				case 'n': out += '\n'; break;
				case 'r': out += '\r'; break;
				case 't': out += '\t'; break;
				case 'u': {
					uint32_t cp;
					if (!Hex4(cp)) return false;
					if (cp >= 0xD800 && cp < 0xDC00 && s.compare(i, 2, "\\u") == 0) {
						size_t save = i;
						i += 2;
						uint32_t lo;
						if (Hex4(lo) && lo >= 0xDC00 && lo < 0xE000) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
						else i = save;
					}
					Utf8(out, cp);
					break;
				}
				default: return false;
			}
		}
		return false;
	}

	bool Value(Node &n) {
		if (++depth > 64) return false;
		Ws();
		if (i >= s.size()) return false;
		bool ok = false;
		char c = s[i];
		if (c == '{') {
			++i;
			n.kind = Node::Object;
			Ws();
			if (i < s.size() && s[i] == '}') { ++i; ok = true; }
			else for (;;) {
				Ws();
				std::string key;
				if (!String(key)) break;
				Ws();
				if (i >= s.size() || s[i] != ':') break;
				++i;
				Node v;
				if (!Value(v)) break;
				n.members.emplace_back(std::move(key), std::move(v));
				Ws();
				if (i < s.size() && s[i] == ',') { ++i; continue; }
				if (i < s.size() && s[i] == '}') { ++i; ok = true; }
				break;
			}
		}
		else if (c == '[') {
			++i;
			n.kind = Node::Array;
			Ws();
			if (i < s.size() && s[i] == ']') { ++i; ok = true; }
			else for (;;) {
				Node v;
				if (!Value(v)) break;
				n.items.push_back(std::move(v));
				Ws();
				if (i < s.size() && s[i] == ',') { ++i; continue; }
				if (i < s.size() && s[i] == ']') { ++i; ok = true; }
				break;
			}
		}
		else if (c == '"') { n.kind = Node::String; ok = String(n.str); }
		else if (Lit("true")) { n.kind = Node::Bool; n.b = true; ok = true; }
		else if (Lit("false")) { n.kind = Node::Bool; n.b = false; ok = true; }
		else if (Lit("null")) { n.kind = Node::Null; ok = true; }
		else {
			size_t st = i;
			while (i < s.size() && (isdigit(static_cast<unsigned char>(s[i])) || s[i] == '-' || s[i] == '+' || s[i] == '.' || s[i] == 'e' || s[i] == 'E')) ++i;
			if (i > st) {
				std::string t(s.substr(st, i - st));
				char *end = nullptr;
				n.num = strtod(t.c_str(), &end);
				n.kind = Node::Number;
				ok = end && *end == 0;
			}
		}
		--depth;
		return ok;
	}
};
}

/// Lê um valor JSON qualquer. Devolve false se o texto for inválido.
inline bool parse(std::string_view text, Node &out) {
	tree_detail::Parser p{text};
	Node n;
	if (!p.Value(n)) return false;
	p.Ws();
	if (p.i != text.size()) return false;
	out = std::move(n);
	return true;
}

/// Número como JSON (inteiros sem ponto; NaN e infinito viram null).
inline std::string number(double v) {
	if (std::isnan(v) || std::isinf(v)) return "null";
	char b[64];
	if (v == std::floor(v) && std::fabs(v) < 1e15) snprintf(b, sizeof(b), "%.0f", v);
	else snprintf(b, sizeof(b), "%.15g", v);
	return b;
}

/// Serializa uma árvore.
inline void write(Node const& n, std::string &out) {
	switch (n.kind) {
		case Node::Null: out += "null"; break;
		case Node::Bool: out += n.b ? "true" : "false"; break;
		case Node::Number: out += number(n.num); break;
		case Node::String: out += quote(n.str); break;
		case Node::Array: {
			out += '[';
			bool first = true;
			for (auto const& v : n.items) { if (!first) out += ','; first = false; write(v, out); }
			out += ']';
			break;
		}
		case Node::Object: {
			out += '{';
			bool first = true;
			for (auto const& m : n.members) {
				if (!first) out += ',';
				first = false;
				out += quote(m.first);
				out += ':';
				write(m.second, out);
			}
			out += '}';
			break;
		}
	}
}

inline std::string to_string(Node const& n) {
	std::string s;
	write(n, s);
	return s;
}

}
