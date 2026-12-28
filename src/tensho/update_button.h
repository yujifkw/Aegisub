// Tensho Edition: botão "Atualizar" na ponta direita da barra principal. Só aparece quando há versão nova.
// Quem consulta, baixa e instala é o companion (companion/Service/UpdateMode.cs); nada é instalado sem o clique.

#pragma once

namespace agi { struct Context; }
class wxToolBar;

namespace tensho::update {

/// Põe o botão (escondido) na barra e, na primeira vez, agenda a checagem de versão.
void Attach(wxToolBar *toolbar, agi::Context *context);

}
