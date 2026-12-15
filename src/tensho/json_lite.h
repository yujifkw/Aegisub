// Tensho Edition: JSON mínimo para o protocolo linha-a-linha com o TenshoPreview.exe --serve.
// Só objetos planos (valores string, número, bool, null); arrays e objetos aninhados são pulados.
// O cajun do libaegisub lê caractere a caractere por istream e fica lento com YTT de vários MB.

#pragma once

#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>

namespace tensho::json {

/// Escapa `s` (UTF-8) como string JSON, com aspas.
inline std::string quote(std::string_view s) {
	std::string out;
	out.reserve(s.size() + 2);
	out += '"';
	for (unsigned char c : s) {
		switch (c) {
			case '"': out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\n': out += "\\n"; break;
			case '\r': out += "\\r"; break;
			case '\t': out += "\\t"; break;
			default:
				if (c < 0x20) {
					static const char hex[] = "0123456789abcdef";
					out += "\\u00";
					out += hex[c >> 4];
					out += hex[c & 15];
				}
				else out += static_cast<char>(c);
		}
	}
	out += '"';
	return out;
}

/// Valor de um campo de um objeto plano.
struct Value {
	enum Kind { Null, String, Number, Bool } kind = Null;
	std::string str;
	double num = 0;
	bool boolean = false;
};

using Object = std::map<std::string, Value, std::less<>>;

namespace detail {
inline void append_utf8(std::string &out, uint32_t cp) {
	if (cp < 0x80) out += static_cast<char>(cp);
	else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
	else if (cp < 0x10000) { out += static_cast<char>(0xE0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
	else { out += static_cast<char>(0xF0 | (cp >> 18)); out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
}

inline bool hex4(const char *p, const char *end, uint32_t &v) {
	if (end - p < 4) return false;
	v = 0;
	for (int i = 0; i < 4; ++i) {
		char c = p[i];
		v <<= 4;
		if (c >= '0' && c <= '9') v |= c - '0';
		else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
		else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
		else return false;
	}
	return true;
}

/// Lê uma string JSON a partir da aspa de abertura em `p`; deixa `p` depois da aspa de fechamento.
inline bool read_string(const char *&p, const char *end, std::string &out) {
	if (p >= end || *p != '"') return false;
	++p;
	out.clear();
	while (p < end) {
		char c = *p++;
		if (c == '"') return true;
		if (c != '\\') { out += c; continue; }
		if (p >= end) return false;
		char e = *p++;
		switch (e) {
			case 'n': out += '\n'; break;
			case 'r': out += '\r'; break;
			case 't': out += '\t'; break;
			case 'b': out += '\b'; break;
			case 'f': out += '\f'; break;
			case 'u': {
				uint32_t cp;
				if (!hex4(p, end, cp)) return false;
				p += 4;
				if (cp >= 0xD800 && cp < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
					uint32_t lo;
					if (hex4(p + 2, end, lo) && lo >= 0xDC00 && lo < 0xE000) {
						cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
						p += 6;
					}
				}
				append_utf8(out, cp);
				break;
			}
			default: out += e;   // \" \\ \/
		}
	}
	return false;
}

inline void skip_ws(const char *&p, const char *end) {
	while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
}

/// Pula um valor qualquer (inclusive array/objeto aninhado).
inline bool skip_value(const char *&p, const char *end) {
	skip_ws(p, end);
	if (p >= end) return false;
	if (*p == '"') { std::string tmp; return read_string(p, end, tmp); }
	if (*p == '[' || *p == '{') {
		int depth = 0;
		while (p < end) {
			char c = *p;
			if (c == '"') { std::string tmp; if (!read_string(p, end, tmp)) return false; continue; }
			++p;
			if (c == '[' || c == '{') ++depth;
			else if (c == ']' || c == '}') { if (--depth == 0) return true; }
		}
		return false;
	}
	while (p < end && *p != ',' && *p != '}' && *p != ']') ++p;
	return true;
}
}

/// Lê um objeto plano. Devolve false se o texto não for um objeto JSON válido.
inline bool parse_object(std::string_view text, Object &out) {
	using namespace detail;
	const char *p = text.data(), *end = p + text.size();
	skip_ws(p, end);
	if (p >= end || *p != '{') return false;
	++p;
	for (;;) {
		skip_ws(p, end);
		if (p < end && *p == '}') return true;
		std::string key;
		if (!read_string(p, end, key)) return false;
		skip_ws(p, end);
		if (p >= end || *p != ':') return false;
		++p;
		skip_ws(p, end);
		if (p >= end) return false;
		Value v;
		if (*p == '"') {
			v.kind = Value::String;
			if (!read_string(p, end, v.str)) return false;
		}
		else if (*p == '[' || *p == '{') {
			if (!skip_value(p, end)) return false;
		}
		else {
			const char *s = p;
			while (p < end && *p != ',' && *p != '}' && *p != ' ' && *p != '\r' && *p != '\n') ++p;
			std::string tok(s, p);
			if (tok == "true" || tok == "false") { v.kind = Value::Bool; v.boolean = tok == "true"; }
			else if (tok == "null") v.kind = Value::Null;
			else { v.kind = Value::Number; v.num = std::strtod(tok.c_str(), nullptr); }
		}
		out[std::move(key)] = std::move(v);
		skip_ws(p, end);
		if (p < end && *p == ',') { ++p; continue; }
		skip_ws(p, end);
		return p < end && *p == '}';
	}
}

}
