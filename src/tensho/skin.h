// Tensho Edition: aparência "suave" dos controles da janela principal (2.6): botões fantasma (sem contorno, fundo
// transparente, hover em `surface2`, ligado com o acento a ~18 %), campos planos de 6 px (fundo `surface2`, borda de
// 1 px só no foco) e o controle segmentado Tempo/Quadro. Só o visual muda: os controles de dentro (TimeEdit etc.)
// continuam os mesmos, com o mesmo comportamento. Só vale com o visual novo (tema que não é o `classico`).

#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include <wx/bmpbndl.h>
#include <wx/control.h>

class wxRadioButton;
class wxSlider;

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

	/// Botão destrutivo (2.7): fica vermelho só ao passar o mouse ("Remover").
	void SetDanger(bool d) { danger = d; Refresh(); }
	/// Texto no acento (ação principal, como "Salvar").
	void SetAccentText(bool a) { accent_text = a; Refresh(); }
	/// Ícone Tensho (por id do Tabler, ex.: "pencil") antes do texto, ou sozinho se o texto for vazio. Ícone sozinho = 32x30.
	void SetLeadingIcon(const char *icon_id) { leading_icon = icon_id; InvalidateBestSize(); Refresh(); }

private:
	void Init();
	void OnPaint(wxPaintEvent &);
	void Click();

	std::string command;
	wxBitmapBundle fallback;
	wxString text;
	bool hover = false, down = false;
	bool danger = false, accent_text = false;
	std::string leading_icon;
	int theme_listener = 0;
};

/// Opções extras da moldura de um campo (2.7).
struct FieldOptions {
	const char *icon = nullptr;   ///< ícone Tabler (id) de 16 px em `text2`, desenhado dentro da moldura, à esquerda do campo
	wxString tooltip;             ///< dica ao passar o mouse sobre a moldura (inclusive o ícone)
	int min_width = 0;            ///< largura mínima da moldura, em px lógicos (0 = a do campo)
	wxString sample;              ///< texto de exemplo: o campo ganha largura mínima para ele (na fonte já aplicada)
	bool arrow = false;           ///< dropdown (2.10): a seta nativa fica escondida e a moldura pinta uma seta discreta em `text2`; clicar nela abre a lista
	std::function<bool()> dimmed; ///< campo mostrando placeholder (2.10): o texto fica em `text2` em vez de `text`
	bool inset = false;           ///< campo sobre um cartão em `surface2` (painel Configurações): fundo `surface` e borda de 1 px sempre
};

/// Põe `ctrl` (um campo de texto, número ou dropdown) dentro de uma moldura plana: fundo `surface2`, 6 px de canto,
/// borda de 1 px no acento quando o campo tem o foco. A moldura passa a ser filha de `ctrl->GetParent()`; o chamador
/// deve pôr o retorno no sizer no lugar de `ctrl`. `monospace` usa fonte de dígitos tabulares (tempos).
wxWindow *Field(wxWindow *ctrl, int min_height, bool monospace = false, FieldOptions const& options = {});

/// Interruptor com rótulo (2.7), no desenho do kit: trilho arredondado (acento quando ligado) e bolinha. Linha inteira
/// clicável; Espaço alterna. Dispara wxEVT_CHECKBOX, como a caixa de seleção que substitui.
class Switch final : public wxControl {
public:
	Switch(wxWindow *parent, wxString const& label);
	~Switch() override;
	bool GetValue() const { return value; }
	void SetValue(bool v) { value = v; Refresh(); }
	bool AcceptsFocus() const override { return IsEnabled() && IsShownOnScreen(); }
	wxSize DoGetBestSize() const override;
	wxColour text_colour;   ///< opcional (vazio: `text` do tema)

private:
	void OnPaint(wxPaintEvent &);
	void Toggle();
	bool value = false, hover = false;
	int theme_listener = 0;
};

/// Slider nativo (wxSlider) pintado com o tema (2.7): trilho fino em `border`, polegar redondo em `text2` que vira o
/// acento no hover e ao arrastar. O comportamento e os eventos são os do wxSlider.
wxSlider *MakeSlider(wxWindow *parent, wxWindowID id, int value, int min, int max, long style);

/// Controle segmentado de duas opções, espelho de dois wxRadioButton que continuam sendo a fonte da verdade
/// (os radios ficam escondidos). Clicar num segmento marca o rádio e dispara wxEVT_RADIOBUTTON nele.
wxWindow *Segmented(wxWindow *parent, wxRadioButton *first, wxRadioButton *second);

}
#endif
