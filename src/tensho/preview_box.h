// Tensho Edition (etapa 2.10): geometria pura da prévia só do texto das ferramentas (src/tensho/lua_ui.cpp).
// A prévia desenha as legendas sem vídeo, acha a caixa que envolve os pixels visíveis de TODOS os quadros, acrescenta
// uma margem e recorta todos os quadros por essa mesma caixa (o texto não pula entre quadros). Sem wx e sem libass,
// para poder ser testada.

#pragma once

#include <algorithm>
#include <climits>
#include <cmath>

namespace tensho::previewbox {

/// Caixa inclusiva em pixels: [x0,x1] x [y0,y1]. Vazia quando nada foi marcado.
struct Box {
	int x0 = INT_MAX, y0 = INT_MAX, x1 = -1, y1 = -1;
	bool Empty() const { return x1 < x0 || y1 < y0; }
	int W() const { return Empty() ? 0 : x1 - x0 + 1; }
	int H() const { return Empty() ? 0 : y1 - y0 + 1; }
};

/// União de duas caixas (a vazia é o elemento neutro).
inline Box Union(Box const& a, Box const& b) {
	if (a.Empty()) return b;
	if (b.Empty()) return a;
	Box r;
	r.x0 = std::min(a.x0, b.x0); r.y0 = std::min(a.y0, b.y0);
	r.x1 = std::max(a.x1, b.x1); r.y1 = std::max(a.y1, b.y1);
	return r;
}

/// Caixa dos pixels com alfa >= `thresh` numa imagem 8 bits de w x h (stride em bytes).
inline Box OfAlpha(const unsigned char *a, int w, int h, int stride, int thresh) {
	Box b;
	for (int y = 0; y < h; ++y) {
		const unsigned char *row = a + static_cast<size_t>(y) * stride;
		for (int x = 0; x < w; ++x) {
			if (row[x] < thresh) continue;
			b.x0 = std::min(b.x0, x); b.x1 = std::max(b.x1, x);
			b.y0 = std::min(b.y0, y); b.y1 = std::max(b.y1, y);
		}
	}
	return b;
}

/// Passa a caixa de uma imagem reduzida para as coordenadas de outra, `f` vezes maior (arredonda para fora), e limita a [0,w)x[0,h).
inline Box Rescale(Box const& b, double f, int w, int h) {
	if (b.Empty()) return b;
	Box r;
	r.x0 = std::max(0, static_cast<int>(std::floor(b.x0 * f)));
	r.y0 = std::max(0, static_cast<int>(std::floor(b.y0 * f)));
	r.x1 = std::min(w - 1, static_cast<int>(std::ceil((b.x1 + 1) * f)) - 1);
	r.y1 = std::min(h - 1, static_cast<int>(std::ceil((b.y1 + 1) * f)) - 1);
	return r;
}

/// Acrescenta a margem nos quatro lados, limitando a [0,w)x[0,h).
inline Box Pad(Box const& b, int margin, int w, int h) {
	if (b.Empty()) return b;
	Box r;
	r.x0 = std::max(0, b.x0 - margin); r.y0 = std::max(0, b.y0 - margin);
	r.x1 = std::min(w - 1, b.x1 + margin); r.y1 = std::min(h - 1, b.y1 + margin);
	return r;
}

struct Fit {
	double scale = 1;
	int w = 0, h = 0;
};

/// Escala que faz a caixa (bw x bh) caber em maxw x maxh, mantendo a proporção. `max_scale` impede ampliar demais texto pequeno.
inline Fit FitInto(int bw, int bh, int maxw, int maxh, double max_scale) {
	Fit f;
	if (bw <= 0 || bh <= 0) return f;
	f.scale = std::min({static_cast<double>(maxw) / bw, static_cast<double>(maxh) / bh, max_scale});
	f.w = std::max(1, static_cast<int>(std::lround(bw * f.scale)));
	f.h = std::max(1, static_cast<int>(std::lround(bh * f.scale)));
	return f;
}

}
