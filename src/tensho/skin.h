// Tensho Edition: aparência "suave" dos controles da janela principal (2.6): botões fantasma (sem contorno, fundo
// transparente, hover em `surface2`, ligado com o acento a ~18 %), campos planos de 6 px (fundo `surface2`, borda de
// 1 px só no foco) e o controle segmentado Tempo/Quadro. Só o visual muda: os controles de dentro (TimeEdit etc.)
// continuam os mesmos, com o mesmo comportamento. Só vale com o visual novo (tema que não é o `classico`).

#pragma once

#include <cstdint>
#include <string>

#include <wx/bmpbndl.h>
#include <wx/control.h>

class wxRadioButton;

#ifdef _WIN32
namespace tensho::skin {

/// Mistura `a` (peso 1 - t) com `b` (peso t).
wxColour Blend(wxColour const& a, wxColour const& b, double t);

/// Desenho dos botões da barra de ferramentas nativa (NM_CUSTOMDRAW): sem contorno, hover/pressionado/ligado em
/// cantos de 6 px. Devolve true se tratou a notificação (então `*result` vale). Chamado por `Toolbar::MSWOnNotify`.
bool ToolbarCustomDraw(wxWindow *toolbar, intptr_t lParam, intptr_t *result);

/// Botão fantasma, com ícone Tensho do comando (`icon_command`) ou texto. Dispara wxEVT_BUTTON ao clicar
/// (ou com Espaço/Enter, se tiver o foco).
class GhostButton final : public wxControl {
public:
	/// Botão com o ícone do comando `icon_command` (18 px; se o tema não tiver ícone, usa `fallback`).
	GhostButton(wxWindow *parent, std::string icon_command, wxBitmapBundle fallback);
	/// Botão de texto.
	GhostButton(wxWindow *parent, wxString const& label);
	~GhostButton() override;

	bool AcceptsFocus() const override { return IsEnabled() && IsShownOnScreen(); }
	wxSize DoGetBestSize() const override;
	bool Enable(bool enable = true) override;

private:
	void Init();
	void OnPaint(wxPaintEvent &);
	void Click();

	std::string command;
	wxBitmapBundle fallback;
	wxString text;
	bool hover = false, down = false;
	int theme_listener = 0;
};

/// Põe `ctrl` (um campo de texto, número ou dropdown) dentro de uma moldura plana: fundo `surface2`, 6 px de canto,
/// borda de 1 px no acento quando o campo tem o foco. A moldura passa a ser filha de `ctrl->GetParent()`; o chamador
/// deve pôr o retorno no sizer no lugar de `ctrl`. `monospace` usa fonte de dígitos tabulares (tempos).
wxWindow *Field(wxWindow *ctrl, int min_height, bool monospace = false);

/// Controle segmentado de duas opções, espelho de dois wxRadioButton que continuam sendo a fonte da verdade
/// (os radios ficam escondidos). Clicar num segmento marca o rádio e dispara wxEVT_RADIOBUTTON nele.
wxWindow *Segmented(wxWindow *parent, wxRadioButton *first, wxRadioButton *second);

}
#endif
