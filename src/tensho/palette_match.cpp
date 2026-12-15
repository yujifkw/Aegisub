// Tensho Edition: busca fuzzy da paleta de comandos (ver palette_match.h).

#include "palette_match.h"

#include <algorithm>
#include <climits>

namespace tensho::palette {

std::u32string DecodeUtf8(std::string_view s) {
	std::u32string out;
	out.reserve(s.size());
	for (size_t i = 0; i < s.size();) {
		unsigned char c = static_cast<unsigned char>(s[i]);
		int n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
		if (n < 0) { out.push_back(0xFFFD); ++i; continue; }
		char32_t cp = n == 0 ? c : (c & (0x3F >> n));
		bool ok = true;
		for (int k = 1; k <= n; ++k) {
			if (i + k >= s.size() || (static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) { ok = false; break; }
			cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
		}
		if (!ok) { out.push_back(0xFFFD); ++i; continue; }
		out.push_back(cp);
		i += n + 1;
	}
	return out;
}

std::string EncodeUtf8(std::u32string_view s) {
	std::string out;
	for (char32_t c : s) {
		if (c < 0x80) out.push_back(static_cast<char>(c));
		else if (c < 0x800) { out.push_back(static_cast<char>(0xC0 | (c >> 6))); out.push_back(static_cast<char>(0x80 | (c & 0x3F))); }
		else if (c < 0x10000) {
			out.push_back(static_cast<char>(0xE0 | (c >> 12)));
			out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
		} else {
			out.push_back(static_cast<char>(0xF0 | (c >> 18)));
			out.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
		}
	}
	return out;
}

char32_t FoldChar(char32_t c) {
	if (c < 0x80) return (c >= 'A' && c <= 'Z') ? c + 32 : c;
	// Latin-1: letras acentuadas maiúsculas e minúsculas
	if (c >= 0xC0 && c <= 0xFF) {
		if (c == 0xD7 || c == 0xF7) return c;
		if (c == 0xDF) return 's';
		char32_t l = c < 0xE0 ? c + 32 : c;   // minúscula
		if (l >= 0xE0 && l <= 0xE5) return 'a';
		if (l == 0xE6) return 'a';
		if (l == 0xE7) return 'c';
		if (l >= 0xE8 && l <= 0xEB) return 'e';
		if (l >= 0xEC && l <= 0xEF) return 'i';
		if (l == 0xF0) return 'd';
		if (l == 0xF1) return 'n';
		if ((l >= 0xF2 && l <= 0xF6) || l == 0xF8) return 'o';
		if (l >= 0xF9 && l <= 0xFC) return 'u';
		if (l == 0xFD || l == 0xFF) return 'y';
		return l;
	}
	// Latin Extended-A (pares maiúscula/minúscula): só as letras mais comuns
	if (c >= 0x100 && c <= 0x17F) {
		static const char kMap[] =
			"aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
		size_t i = c - 0x100;
		if (i < sizeof(kMap) - 1) return static_cast<char32_t>(kMap[i]);
	}
	return c;
}

std::u32string Fold(std::string_view utf8) {
	std::u32string s = DecodeUtf8(utf8);
	for (auto &c : s) c = FoldChar(c);
	return s;
}

namespace {

constexpr int kNeg = INT_MIN / 2;
constexpr int kBase = 16;
constexpr int kConsecutive = 18;
constexpr int kWordStart = 14;
constexpr int kNameStart = 24;
constexpr int kGap = 2;
constexpr int kLeadCap = 6;

bool IsAlnum(char32_t c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c >= 0x80; }

int BaseScore(std::u32string_view h, size_t i) {
	if (i == 0) return kBase + kNameStart;
	return kBase + (IsAlnum(h[i - 1]) ? 0 : kWordStart);
}

}

FieldMatch MatchField(std::u32string_view hay, std::u32string_view needle) {
	FieldMatch r;
	const size_t n = hay.size(), m = needle.size();
	if (m == 0 || n < m) return r;
	std::vector<int> f(m * n, kNeg);
	std::vector<int> par(m * n, -1);

	for (size_t i = 0; i < n; ++i)
		if (hay[i] == needle[0]) f[i] = BaseScore(hay, i) - static_cast<int>(std::min<size_t>(i, kLeadCap));

	for (size_t j = 1; j < m; ++j) {
		int best = kNeg, best_k = -1;   // max de f[j-1][k] + k*kGap para k <= i-2
		for (size_t i = j; i < n; ++i) {
			if (i >= 2) {
				size_t k = i - 2;
				int v = f[(j - 1) * n + k];
				if (v > kNeg && v + static_cast<int>(k) * kGap > best) { best = v + static_cast<int>(k) * kGap; best_k = static_cast<int>(k); }
			}
			if (hay[i] != needle[j]) continue;
			int cand = kNeg, from = -1;
			int prev = f[(j - 1) * n + (i - 1)];
			if (prev > kNeg) { cand = prev + kConsecutive; from = static_cast<int>(i - 1); }
			if (best_k >= 0) {
				int g = best - static_cast<int>(i - 1) * kGap;
				if (g > cand) { cand = g; from = best_k; }
			}
			if (from < 0) continue;
			f[j * n + i] = cand + BaseScore(hay, i);
			par[j * n + i] = from;
		}
	}

	int top = kNeg, top_i = -1;
	for (size_t i = 0; i < n; ++i)
		if (f[(m - 1) * n + i] > top) { top = f[(m - 1) * n + i]; top_i = static_cast<int>(i); }
	if (top_i < 0) return r;

	r.ok = true;
	r.score = top;
	r.pos.assign(m, 0);
	int i = top_i;
	for (size_t j = m; j-- > 0;) {
		r.pos[j] = i;
		i = par[j * n + i];
	}
	return r;
}

std::vector<Ranked> Rank(std::vector<Candidate> const& items, std::string_view query) {
	std::vector<Ranked> out;
	std::u32string needle;
	for (char32_t c : Fold(query))
		if (c != ' ' && c != '\t') needle.push_back(c);

	if (needle.empty()) {
		out.reserve(items.size());
		for (size_t i = 0; i < items.size(); ++i) out.push_back({i, 0, {}});
		return out;
	}

	const int len = static_cast<int>(needle.size());
	std::vector<std::u32string> sort_keys;   // nome dobrado, para o desempate
	sort_keys.reserve(items.size());
	for (size_t idx = 0; idx < items.size(); ++idx) {
		Candidate const& c = items[idx];
		std::u32string name = Fold(c.name);
		sort_keys.push_back(name);
		struct Field { std::u32string text; int weight; int min_per_char; bool is_name; };
		Field fields[] = {
			{name, 100, 6, true},
			{Fold(c.name_en), 95, 6, false},
			{Fold(c.id), 80, 6, false},
			{Fold(c.help), 35, 28, false},
		};
		int best = kNeg;
		std::vector<int> name_pos;
		for (auto &f : fields) {
			if (f.text.empty()) continue;
			FieldMatch m = MatchField(f.text, needle);
			if (!m.ok || m.score < f.min_per_char * len) continue;
			int s = m.score * f.weight / 100;
			if (s > best) best = s;
			if (f.is_name) name_pos = m.pos;
		}
		if (best == kNeg) continue;
		// um nome casado só em outro campo mantém os destaques do nome, se ele também casar
		out.push_back({idx, best + c.boost, std::move(name_pos)});
	}

	std::stable_sort(out.begin(), out.end(), [&](Ranked const& a, Ranked const& b) {
		if (a.score != b.score) return a.score > b.score;
		size_t la = sort_keys[a.index].size(), lb = sort_keys[b.index].size();
		if (la != lb) return la < lb;
		return sort_keys[a.index] < sort_keys[b.index];
	});
	return out;
}

std::vector<std::pair<std::string, bool>> Segments(std::string_view utf8, std::vector<int> const& pos) {
	std::u32string s = DecodeUtf8(utf8);
	std::vector<std::pair<std::string, bool>> out;
	size_t start = 0;
	bool cur = false;
	auto flush = [&](size_t end) {
		if (end > start) out.emplace_back(EncodeUtf8(std::u32string_view(s).substr(start, end - start)), cur);
		start = end;
	};
	for (size_t i = 0; i < s.size(); ++i) {
		bool hit = std::find(pos.begin(), pos.end(), static_cast<int>(i)) != pos.end();
		if (hit != cur) { flush(i); cur = hit; }
	}
	flush(s.size());
	return out;
}

}
