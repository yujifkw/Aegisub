// Tensho Edition: cartões (2.3c). Cada área principal da janela (vídeo, áudio, caixa de edição e grade) fica
// dentro de um cartão: fundo `surface`, borda de 1 px e cantos arredondados, com 3 px de respiro de cada lado
// (6 px entre cartões). Com o tema `classico` o cartão é transparente e sem margem.

#pragma once

class wxWindow;

#ifdef _WIN32
namespace tensho {

/// Cria um cartão no lugar de `w` (filho do mesmo pai) e coloca `w` dentro dele. Devolve o cartão, que é o que
/// o sizer deve guardar (e mostrar/esconder). Chame antes de pôr `w` num sizer.
wxWindow *Wrap(wxWindow *w);

/// O cartão que contém `w`, ou o próprio `w` se não houver.
wxWindow *CardOf(wxWindow *w);

/// Faz o fundo de `panel` (o painel que guarda os cartões) seguir a cor `window` do tema.
void FollowWindowColour(wxWindow *panel);

/// Margem entre os cartões e a borda da janela (px lógicos; 0 no tema `classico`).
int OuterMargin();

/// Refaz o layout de w e dos ancestrais ate a janela de topo (o cartao esconde do pai a mudanca de tamanho minimo).
void RelayoutAbove(wxWindow *w);

}
#else
namespace tensho {
inline wxWindow *Wrap(wxWindow *w) { return w; }
inline wxWindow *CardOf(wxWindow *w) { return w; }
inline void FollowWindowColour(wxWindow *) {}
inline int OuterMargin() { return 0; }
inline void RelayoutAbove(wxWindow *) {}
}
#endif
