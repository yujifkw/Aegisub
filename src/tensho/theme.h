// Tensho Edition: temas da interface (2.3b). Um tema é um JSON em ?data/tensho/themes ou ?user/tensho/themes
// com a paleta da interface (`ui`) e as opções Colour/* (`colour`). A parte pura está em theme_core.h.

#pragma once

#include <wx/colour.h>

#include <functional>
#include <string>
#include <vector>

class OptionPage;
struct PageSection;
class wxWindow;

namespace tensho::theme {

/// Paleta da interface do tema atual, já como wxColour. `border_solid` é a borda sobre o fundo da janela.
struct Palette {
	wxColour window, surface, surface2, text, text2, border_solid, accent, accent_dim;
};

/// Tema aplicado agora. Antes de ApplyInitial devolve a paleta clássica (clara).
Palette const& Ui();
bool IsDark();
/// Visual novo (cartões, ícones de linha, grade lisa): vale em todos os temas menos o `classico`.
bool Modern();

struct Info {
	std::string id;
	std::string name;
	bool dark = false;
};

/// Temas encontrados (os de ?user vencem os de ?data com o mesmo id), em ordem alfabética do nome.
std::vector<Info> List();

/// Opção `Tensho/Theme` (sistema, id ou nome de arquivo) -> id do tema que vale agora.
std::string ResolvedId();

/// Antes de criar a janela principal (main.cpp): resolve o tema, grava as cores se o tema mudou e liga o
/// modo escuro dos controles nativos. Não faz nada de errado se os arquivos faltarem.
void ApplyInitial();

/// Aplica o tema da opção `Tensho/Theme` agora, nas janelas abertas. Devolve true se o modo claro/escuro
/// dos controles nativos mudou desde que o programa abriu (precisa reiniciar para valer).
bool ApplyCurrent();

/// Pergunta "Reiniciar agora / Depois" e, se for o caso, fecha o Aegisub e abre outro.
void OfferRestart(wxWindow *parent);

/// Ouve trocas de tema. Devolve um id para RemoveListener.
int AddListener(std::function<void()> fn);
void RemoveListener(int id);

/// Bloco `ui` como JSON, para o renderer.
std::string UiJson();

/// Preferências > Interface: lista "Tema" (aplica no OK e no Aplicar).
void AddPreferencesRow(OptionPage *page, PageSection section);

}
