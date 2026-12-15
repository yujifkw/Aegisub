// Tensho Edition: seletor "Aegisub | YouTube" da linha de baixo do VideoBox (etapa 2.3a).
// Controle desenhado por nós, nas cores do tema (theme.h). Quem decide o que cada lado mostra é o PreviewPanel.

#pragma once

namespace agi { struct Context; }
class wxWindow;

namespace tensho {

/// Cria o seletor como filho de `box` (o VideoBox) e o registra, junto com o `display` da caixa, no PreviewPanel.
/// Quem destrói o VideoBox destrói o seletor, que se desregistra.
wxWindow *CreateSideSelector(wxWindow *box, agi::Context *context, wxWindow *display);

}
