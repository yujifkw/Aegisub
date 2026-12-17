// Tensho Edition: aparência suave dos controles (ver skin.h).

#include "skin.h"
#include "icons.h"
#include "theme.h"

#include <algorithm>
#include <memory>
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#pragma comment(lib, "uxtheme.lib")

#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/combobox.h>
#include <wx/font.h>
#include <wx/fontenum.h>
#include <wx/graphics.h>
#include <wx/panel.h>
#include <wx/radiobut.h>
#include <wx/sizer.h>
#include <wx/slider.h>
#include <wx/textctrl.h>

namespace tensho::skin {

wxColour Blend(wxColour const& a, wxColour const& b, double t) {
	auto mix = [t](int x, int y) { return static_cast<unsigned char>(std::clamp(int(x + (y - x) * t + 0.5), 0, 255)); };
	return wxColour(mix(a.Red(), b.Red()), mix(a.Green(), b.Green()), mix(a.Blue(), b.Blue()));
}

namespace {
COLORREF Rgb(wxColour const& c) { return RGB(c.Red(), c.Green(), c.Blue()); }

/// Fundo de um botão nos estados: nenhum (transparente), hover, pressionado, ligado.
wxColour ButtonFill(bool checked, bool hot, bool pressed, bool *any) {
	auto const& p = theme::Ui();
	*any = true;
	if (pressed) return Blend(p.surface2, p.text, 0.10);
	if (checked) return Blend(p.surface, p.accent, hot ? 0.28 : 0.18);
	if (hot) return p.surface2;
	*any = false;
	return p.surface;
}

void FillRounded(HDC hdc, RECT const& rc, wxColour const& fill, int radius) {
	std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::CreateFromNativeHDC(hdc));
	if (!gc) return;
	gc->SetAntialiasMode(wxANTIALIAS_DEFAULT);
	gc->SetPen(*wxTRANSPARENT_PEN);
	gc->SetBrush(wxBrush(fill));
	gc->DrawRoundedRectangle(rc.left + 1, rc.top + 1, rc.right - rc.left - 2, rc.bottom - rc.top - 2, radius);
}
}

bool ToolbarCustomDraw(wxWindow *toolbar, intptr_t lParam, intptr_t *result) {
	auto *hdr = reinterpret_cast<NMHDR *>(lParam);
	if (hdr->code != NM_CUSTOMDRAW || !theme::Modern()) return false;
	auto *d = reinterpret_cast<NMTBCUSTOMDRAW *>(lParam);
	switch (d->nmcd.dwDrawStage) {
	case CDDS_PREPAINT: {
		// 2.7: o fundo da barra é o do cartão (`surface`), não o BTNFACE do sistema, que fica mais claro
		// (só no escuro: no claro o pai é cinza e o fundo padrão do sistema já combina)
		if (theme::IsDark()) {
			HBRUSH br = CreateSolidBrush(Rgb(toolbar->GetParent()->GetBackgroundColour()));
			FillRect(d->nmcd.hdc, &d->nmcd.rc, br);
			DeleteObject(br);
		}
		*result = CDRF_NOTIFYITEMDRAW;
		return true;
	}
	case CDDS_ITEMPREPAINT: {
		UINT st = d->nmcd.uItemState;
		bool any = false;
		wxColour fill = ButtonFill(st & CDIS_CHECKED, st & CDIS_HOT, st & CDIS_SELECTED, &any);
		if (any && !(st & CDIS_DISABLED)) FillRounded(d->nmcd.hdc, d->nmcd.rc, fill, toolbar->FromDIP(6));
		d->clrText = Rgb(theme::Ui().text);
		// sem fundo nem bordas do sistema, e o ícone não "afunda" ao apertar
		*result = TBCDRF_NOBACKGROUND | TBCDRF_NOEDGES | TBCDRF_NOOFFSET | TBCDRF_USECDCOLORS;
		return true;
	}
	}
	return false;
}

// ---- GhostButton -------------------------------------------------------------------------------------------------

GhostButton::GhostButton(wxWindow *parent, std::string icon_command, wxBitmapBundle fb)
: wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxTAB_TRAVERSAL)
, command(std::move(icon_command)), fallback(std::move(fb)) {
	Init();
}

GhostButton::GhostButton(wxWindow *parent, wxString const& label)
: wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxTAB_TRAVERSAL), text(label) {
	Init();
}

void GhostButton::Init() {
	SetBackgroundStyle(wxBG_STYLE_PAINT);
	Bind(wxEVT_PAINT, &GhostButton::OnPaint, this);
	Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent &) { hover = true; Refresh(); });
	Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &) { hover = false; Refresh(); });
	Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &) { if (!IsEnabled()) return; down = true; CaptureMouse(); SetFocus(); Refresh(); });
	Bind(wxEVT_LEFT_UP, [this](wxMouseEvent &e) {
		if (!down) return;
		down = false;
		if (HasCapture()) ReleaseMouse();
		Refresh();
		if (GetClientRect().Contains(e.GetPosition())) Click();
	});
	Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent &) { down = false; Refresh(); });
	Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent &e) { Refresh(); e.Skip(); });
	Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent &e) { Refresh(); e.Skip(); });
	Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent &e) {
		if (e.GetKeyCode() == WXK_SPACE || e.GetKeyCode() == WXK_RETURN) Click();
		else e.Skip();
	});
	theme_listener = theme::AddListener([this] { Refresh(); });
}

GhostButton::~GhostButton() { theme::RemoveListener(theme_listener); }

void GhostButton::Click() {
	wxCommandEvent evt(wxEVT_BUTTON, GetId());
	evt.SetEventObject(this);
	ProcessWindowEvent(evt);
}

bool GhostButton::Enable(bool enable) {
	bool r = wxControl::Enable(enable);
	Refresh();
	return r;
}

wxSize GhostButton::DoGetBestSize() const {
	if (!command.empty() || (text.empty() && !leading_icon.empty())) return wxSize(FromDIP(32), FromDIP(30));
	wxSize t = GetTextExtent(text);
	int icon = leading_icon.empty() ? 0 : FromDIP(18 + 6);
	return wxSize(t.x + icon + FromDIP(20), std::max(t.y + FromDIP(10), FromDIP(28)));
}

void GhostButton::OnPaint(wxPaintEvent &) {
	wxAutoBufferedPaintDC bdc(this);
	wxGCDC dc(bdc);
	auto const& p = theme::Ui();
	wxSize sz = GetClientSize();
	dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
	dc.Clear();
	bool any = false;
	wxColour fill = ButtonFill(false, hover && IsEnabled(), down, &any);
	bool red = danger && hover && IsEnabled();
	if (red) { fill = Blend(GetParent()->GetBackgroundColour(), wxColour(229, 72, 77), down ? 0.30 : 0.18); any = true; }
	if (any) {
		dc.SetPen(*wxTRANSPARENT_PEN);
		dc.SetBrush(wxBrush(fill));
		dc.DrawRoundedRectangle(0, 0, sz.x, sz.y, FromDIP(6));
	}
	if (HasFocus() && !down) {
		dc.SetPen(wxPen(p.accent, 1));
		dc.SetBrush(*wxTRANSPARENT_BRUSH);
		dc.DrawRoundedRectangle(0, 0, sz.x, sz.y, FromDIP(6));
	}
	if (!command.empty()) {
		wxBitmapBundle b = icons::Bundle(command.c_str(), 18);
		if (!b.IsOk()) b = fallback;
		if (b.IsOk()) {
			wxBitmap bmp = b.GetBitmapFor(this);
			if (!IsEnabled()) bmp = bmp.ConvertToDisabled();
			wxSize logical = b.GetPreferredLogicalSizeFor(this);
			dc.DrawBitmap(bmp, (sz.x - logical.x) / 2, (sz.y - logical.y) / 2, true);
		}
	}
	else {
		dc.SetFont(GetFont());
		wxColour fg = !IsEnabled() ? p.text2 : red ? wxColour(229, 72, 77) : accent_text ? p.accent : p.text;
		dc.SetTextForeground(fg);
		wxSize t = dc.GetTextExtent(text);
		int icon_w = leading_icon.empty() ? 0 : FromDIP(18);
		int gap = (icon_w && !text.empty()) ? FromDIP(6) : 0;
		int x = (sz.x - (icon_w + gap + t.x)) / 2;
		if (icon_w) {
			wxBitmapBundle ib = icons::ById(leading_icon.c_str(), 18, fg, red ? fg : p.text2);
			if (ib.IsOk()) {
				wxBitmap bmp = ib.GetBitmapFor(this);
				dc.DrawBitmap(bmp, x, (sz.y - bmp.GetLogicalHeight()) / 2, true);
			}
		}
		if (!text.empty()) dc.DrawText(text, x + icon_w + gap, (sz.y - t.y) / 2);
	}
}

// ---- Field -------------------------------------------------------------------------------------------------------

namespace {
/// Dropdown (2.10): corta fora a seta nativa do combo. O combo é maior que o painel (a seta nativa fica na parte que
/// sobra, escondida) e a moldura desenha a própria seta, discreta.
class ClipPanel final : public wxPanel {
public:
	explicit ClipPanel(wxWindow *parent) : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxCLIP_CHILDREN) {
		Bind(wxEVT_SIZE, [this](wxSizeEvent &e) { Place(); e.Skip(); });
	}
	void Hold(wxWindow *c) {
		held = c;
		// sem o estilo visual do sistema (que ignora as cores do tema e desenha borda própria): as cores do wx valem
		// e a moldura da própria combo é cortada pelo painel
		SetWindowTheme(reinterpret_cast<HWND>(c->GetHWND()), L"", L"");
		EnumChildWindows(reinterpret_cast<HWND>(c->GetHWND()), [](HWND h, LPARAM) -> BOOL { SetWindowTheme(h, L"", L""); return TRUE; }, 0);
		SetMinSize(wxSize(std::max(FromDIP(20), c->GetSize().x - ButtonWidth()), c->GetBestSize().y - 2 * kCrop));
		Place();
	}
private:
	static constexpr int kCrop = 3;   // px: a moldura 3D da combo (sem tema) fica fora do painel
	int ButtonWidth() const { return wxSystemSettings::GetMetric(wxSYS_VSCROLL_X, const_cast<ClipPanel *>(this)) + FromDIP(6); }
	void Place() {
		if (!held) return;
		wxSize cs = GetClientSize();
		int h = held->GetBestSize().y;
		held->SetSize(-kCrop, -kCrop, cs.x + ButtonWidth() + kCrop, h);
	}
	wxWindow *held = nullptr;
};

class FieldBox final : public wxPanel {
public:
	FieldBox(wxWindow *parent, wxWindow *ctrl, int min_height, bool mono, FieldOptions const& opt)
	: wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxFULL_REPAINT_ON_RESIZE), ctrl(ctrl)
	, icon(opt.icon ? opt.icon : ""), inset(opt.inset), arrow(opt.arrow), dimmed(opt.dimmed) {
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		if (arrow) {
			clip = new ClipPanel(this);
			ctrl->Reparent(clip);
		}
		else ctrl->Reparent(this);
		if (mono) {
			wxFont f = ctrl->GetFont();
			for (const char *face : {"Cascadia Mono", "Consolas"}) {
				if (wxFontEnumerator::IsValidFacename(face)) { f.SetFaceName(face); break; }
			}
			ctrl->SetFont(f);
		}
		if (!opt.sample.empty()) {
			if (auto *tc = dynamic_cast<wxTextCtrl *>(ctrl)) tc->SetInitialSize(tc->GetSizeFromText(opt.sample));
			else ctrl->SetInitialSize(wxSize(ctrl->GetTextExtent(opt.sample).x + FromDIP(30), -1));
		}
		auto *s = new wxBoxSizer(wxHORIZONTAL);
		// com ícone: 8 px de respiro, 16 px do ícone e 4 px até o campo (o ícone é pintado pela moldura)
		if (!icon.empty()) s->AddSpacer(FromDIP(8 + 16 + 2));
		if (arrow) {
			clip->Hold(ctrl);
			s->Add(clip, 1, wxALIGN_CENTER_VERTICAL);
			s->AddSpacer(FromDIP(kArrowStrip));
		}
		else s->Add(ctrl, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, FromDIP(icon.empty() ? 6 : 4));
		SetSizer(s);
		SetMinSize(wxSize(opt.min_width ? FromDIP(opt.min_width) : -1, min_height));
		if (!opt.tooltip.empty()) SetToolTip(opt.tooltip);
		Bind(wxEVT_PAINT, &FieldBox::OnPaint, this);
		auto focus = [this](wxFocusEvent &e) { e.Skip(); CallAfter([this] { Refresh(); }); };
		Bind(wxEVT_CHILD_FOCUS, [this](wxChildFocusEvent &e) { e.Skip(); Refresh(); });
		ctrl->Bind(wxEVT_SET_FOCUS, focus);
		ctrl->Bind(wxEVT_KILL_FOCUS, focus);
		Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &e) {
			this->ctrl->SetFocus();
			if (arrow && e.GetX() >= GetClientSize().x - FromDIP(kArrowStrip))
				if (auto *cb = dynamic_cast<wxComboBox *>(this->ctrl)) cb->Popup();   // a seta é desenhada pela moldura
		});
		Apply();
		theme_listener = theme::AddListener([this] { Apply(); });
	}
	~FieldBox() override { theme::RemoveListener(theme_listener); }

private:
	void Apply() {
		auto const& p = theme::Ui();
		SetBackgroundColour(GetParent()->GetBackgroundColour());
		ctrl->SetBackgroundColour(inset ? p.surface : p.surface2);
		ctrl->SetForegroundColour(dimmed && dimmed() ? p.text2 : p.text);
		if (clip) clip->SetBackgroundColour(inset ? p.surface : p.surface2);
		Refresh();
	}

	bool Focused() const {
		wxWindow *f = wxWindow::FindFocus();
		for (; f; f = f->GetParent()) if (f == ctrl) return true;
		return false;
	}

	void OnPaint(wxPaintEvent &) {
		wxAutoBufferedPaintDC bdc(this);
		wxGCDC dc(bdc);
		auto const& p = theme::Ui();
		wxSize sz = GetClientSize();
		dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
		dc.Clear();
		if (Focused()) dc.SetPen(wxPen(p.accent, 1));
		else if (inset) dc.SetPen(wxPen(p.border_solid, 1));
		else dc.SetPen(*wxTRANSPARENT_PEN);
		dc.SetBrush(wxBrush(inset ? p.surface : p.surface2));
		dc.DrawRoundedRectangle(0, 0, sz.x, sz.y, FromDIP(6));
		if (arrow) {
			wxBitmapBundle ab = icons::ById("chevron-down", 14, p.text2, p.text2);
			if (ab.IsOk()) {
				wxBitmap bmp = ab.GetBitmapFor(this);
				dc.DrawBitmap(bmp, sz.x - FromDIP(kArrowStrip) + (FromDIP(kArrowStrip) - bmp.GetLogicalWidth()) / 2 - FromDIP(2), (sz.y - bmp.GetLogicalHeight()) / 2, true);
			}
		}
		if (!icon.empty()) {
			wxBitmapBundle b = icons::ById(icon.c_str(), 16, p.text2, p.text2);
			if (b.IsOk()) {
				wxBitmap bmp = b.GetBitmapFor(this);
				dc.DrawBitmap(bmp, FromDIP(8), (sz.y - bmp.GetLogicalHeight()) / 2, true);
			}
		}
	}

	static constexpr int kArrowStrip = 22;   // DIP reservados à direita para a seta
	wxWindow *ctrl;
	ClipPanel *clip = nullptr;
	std::string icon;
	bool inset = false, arrow = false;
	std::function<bool()> dimmed;
	int theme_listener = 0;
};
}

wxWindow *Field(wxWindow *ctrl, int min_height, bool monospace, FieldOptions const& options) {
	ctrl->SetWindowStyleFlag((ctrl->GetWindowStyleFlag() & ~wxBORDER_MASK) | wxBORDER_NONE);
	return new FieldBox(ctrl->GetParent(), ctrl, min_height, monospace, options);
}

// ---- Segmented ---------------------------------------------------------------------------------------------------

namespace {
class SegmentedBox final : public wxControl {
public:
	SegmentedBox(wxWindow *parent, wxRadioButton *a, wxRadioButton *b)
	: wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE), radios{a, b} {
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		for (auto *r : radios) r->Hide();
		Bind(wxEVT_PAINT, &SegmentedBox::OnPaint, this);
		Bind(wxEVT_LEFT_UP, &SegmentedBox::OnClick, this);
		Bind(wxEVT_UPDATE_UI, [this](wxUpdateUIEvent &) { Poll(); });
		Bind(wxEVT_IDLE, [this](wxIdleEvent &e) { Poll(); e.Skip(); });
		theme_listener = theme::AddListener([this] { Refresh(); });
		Poll();
	}
	~SegmentedBox() override { theme::RemoveListener(theme_listener); }

	bool AcceptsFocus() const override { return false; }

	wxSize DoGetBestSize() const override {
		int w = 0, h = FromDIP(28);
		for (auto *r : radios) w += GetTextExtent(Label(r)).x + FromDIP(22);
		return wxSize(w + FromDIP(4), h);
	}

private:
	static wxString Label(wxRadioButton *r) { return wxControl::RemoveMnemonics(r->GetLabel()); }

	void Poll() {
		int state = (radios[0]->GetValue() ? 1 : 0) | (radios[1]->GetValue() ? 2 : 0) | (radios[1]->IsEnabled() ? 4 : 0);
		if (state != last) { last = state; Refresh(); }
	}

	int SegmentAt(int x) const { return x < GetClientSize().x / 2 ? 0 : 1; }

	void OnClick(wxMouseEvent &e) {
		int i = SegmentAt(e.GetX());
		if (!radios[i]->IsEnabled() || radios[i]->GetValue()) return;
		radios[i]->SetValue(true);
		wxCommandEvent evt(wxEVT_RADIOBUTTON, radios[i]->GetId());
		evt.SetEventObject(radios[i]);
		evt.SetInt(1);
		radios[i]->GetEventHandler()->ProcessEvent(evt);
		Poll();
	}

	void OnPaint(wxPaintEvent &) {
		wxAutoBufferedPaintDC bdc(this);
		wxGCDC dc(bdc);
		auto const& p = theme::Ui();
		wxSize sz = GetClientSize();
		dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
		dc.Clear();
		dc.SetPen(*wxTRANSPARENT_PEN);
		// trilho: num pai já em surface2 (cartão de Configurações) usa surface para não sumir
		wxColour track = GetParent()->GetBackgroundColour() == p.surface2 ? p.surface : p.surface2;
		dc.SetBrush(wxBrush(track));
		dc.DrawRoundedRectangle(0, 0, sz.x, sz.y, FromDIP(6));
		int half = sz.x / 2, pad = FromDIP(2);
		dc.SetFont(GetFont());
		for (int i = 0; i < 2; ++i) {
			wxRect seg(i * half, 0, i ? sz.x - half : half, sz.y);
			bool on = radios[i]->GetValue(), enabled = radios[i]->IsEnabled();
			if (on) {
				dc.SetBrush(wxBrush(Blend(track, p.accent, 0.30)));
				dc.DrawRoundedRectangle(seg.Deflate(pad), FromDIP(5));
			}
			dc.SetTextForeground(!enabled ? Blend(track, p.text2, 0.6) : on ? p.text : p.text2);
			wxString l = Label(radios[i]);
			wxSize t = dc.GetTextExtent(l);
			dc.DrawText(l, seg.x + (seg.width - t.x) / 2, (sz.y - t.y) / 2);
		}
	}

	wxRadioButton *radios[2];
	int last = -1;
	int theme_listener = 0;
};
}

wxWindow *Segmented(wxWindow *parent, wxRadioButton *first, wxRadioButton *second) {
	return new SegmentedBox(parent, first, second);
}

// ---- Switch --------------------------------------------------------------------------------------------------------

Switch::Switch(wxWindow *parent, wxString const& label)
: wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxTAB_TRAVERSAL) {
	SetLabel(label);
	SetBackgroundStyle(wxBG_STYLE_PAINT);
	Bind(wxEVT_PAINT, &Switch::OnPaint, this);
	Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) { });
	Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent &) { hover = true; Refresh(); });
	Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &) { hover = false; Refresh(); });
	Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &) { if (IsEnabled()) { SetFocus(); Toggle(); } });
	Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent &e) { Refresh(); e.Skip(); });
	Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent &e) { Refresh(); e.Skip(); });
	Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent &e) { if (e.GetKeyCode() == WXK_SPACE) Toggle(); else e.Skip(); });
	theme_listener = theme::AddListener([this] { Refresh(); });
}

Switch::~Switch() { theme::RemoveListener(theme_listener); }

void Switch::Toggle() {
	value = !value;
	Refresh();
	wxCommandEvent evt(wxEVT_CHECKBOX, GetId());
	evt.SetEventObject(this);
	evt.SetInt(value ? 1 : 0);
	ProcessWindowEvent(evt);
}

wxSize Switch::DoGetBestSize() const {
	wxSize t = GetTextExtent(GetLabel());
	return wxSize(FromDIP(12 + 12 + 8 + 34) + t.x, FromDIP(30));
}

void Switch::OnPaint(wxPaintEvent &) {
	wxAutoBufferedPaintDC bdc(this);
	wxGCDC dc(bdc);
	auto const& p = theme::Ui();
	wxSize sz = GetClientSize();
	wxColour bg = GetParent()->GetBackgroundColour();
	dc.SetBackground(wxBrush(bg));
	dc.Clear();
	if (hover && IsEnabled()) {   // realce da linha, na mesma margem (8 px) da lista de ferramentas
		dc.SetPen(*wxTRANSPARENT_PEN);
		dc.SetBrush(wxBrush(Blend(bg, p.text, 0.08)));
		dc.DrawRoundedRectangle(FromDIP(8), 0, sz.x - FromDIP(16), sz.y, FromDIP(6));
	}
	// rótulo à esquerda (12 px), cortado antes do interruptor
	int tw = FromDIP(34), th = FromDIP(18);
	int tx = sz.x - FromDIP(12) - tw, ty = (sz.y - th) / 2;
	dc.SetFont(GetFont());
	dc.SetTextForeground(IsEnabled() ? (text_colour.IsOk() ? text_colour : p.text) : p.text2);
	wxString label = GetLabel();
	wxSize ts = dc.GetTextExtent(label);
	dc.SetClippingRegion(wxRect(0, 0, std::max(0, tx - FromDIP(6)), sz.y));
	dc.DrawText(label, FromDIP(12), (sz.y - ts.y) / 2);
	dc.DestroyClippingRegion();
	// trilho e bolinha
	wxColour track = value ? p.accent : Blend(bg, p.text, 0.22);
	dc.SetPen(*wxTRANSPARENT_PEN);
	dc.SetBrush(wxBrush(track));
	dc.DrawRoundedRectangle(tx, ty, tw, th, th / 2.0);
	int knob = th - FromDIP(6);
	int kx = value ? tx + tw - knob - FromDIP(3) : tx + FromDIP(3);
	dc.SetBrush(wxBrush(value ? wxColour(255, 255, 255) : Blend(bg, p.text, 0.80)));
	dc.DrawEllipse(kx, ty + FromDIP(3), knob, knob);
	if (HasFocus()) {
		dc.SetPen(wxPen(p.accent, 1));
		dc.SetBrush(*wxTRANSPARENT_BRUSH);
		dc.DrawRoundedRectangle(FromDIP(8), 0, sz.x - FromDIP(16), sz.y, FromDIP(6));
	}
}

// ---- Slider ------------------------------------------------------------------------------------------------------

namespace {
class ThemedSlider final : public wxSlider {
public:
	ThemedSlider(wxWindow *parent, wxWindowID id, int value, int min, int max, long style)
	: wxSlider(parent, id, value, min, max, wxDefaultPosition, wxDefaultSize, style) {
		Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent &e) { hover = true; Refresh(); e.Skip(); });
		Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &e) { hover = false; Refresh(); e.Skip(); });
		Bind(wxEVT_SCROLL_THUMBTRACK, [this](wxScrollEvent &e) { dragging = true; Refresh(); e.Skip(); });
		Bind(wxEVT_SCROLL_THUMBRELEASE, [this](wxScrollEvent &e) { dragging = false; Refresh(); e.Skip(); });
		Bind(wxEVT_SCROLL_CHANGED, [this](wxScrollEvent &e) { dragging = false; Refresh(); e.Skip(); });
		theme_listener = theme::AddListener([this] { Refresh(); });
	}
	~ThemedSlider() override { theme::RemoveListener(theme_listener); }

	bool MSWOnNotify(int idCtrl, WXLPARAM lParam, WXLPARAM *result) override {
		auto *hdr = reinterpret_cast<NMHDR *>(lParam);
		if (hdr->code != NM_CUSTOMDRAW || !theme::Modern() || hdr->hwndFrom != GetHWND())
			return wxSlider::MSWOnNotify(idCtrl, lParam, result);
		auto *d = reinterpret_cast<NMCUSTOMDRAW *>(lParam);
		if (d->dwDrawStage != CDDS_PREPAINT) { *result = CDRF_DODEFAULT; return true; }
		Paint(d->hdc);
		*result = CDRF_SKIPDEFAULT;   // desenhamos tudo (inclusive o foco): nada do desenho nativo
		return true;
	}

private:
	void Paint(HDC hdc) {
		auto const& p = theme::Ui();
		RECT client;
		::GetClientRect(GetHWND(), &client);
		wxColour bg = GetParent()->GetBackgroundColour();
		HBRUSH br = CreateSolidBrush(Rgb(bg));
		FillRect(hdc, &client, br);
		DeleteObject(br);
		RECT ch{}, th{};
		SendMessage(GetHWND(), TBM_GETCHANNELRECT, 0, reinterpret_cast<LPARAM>(&ch));
		SendMessage(GetHWND(), TBM_GETTHUMBRECT, 0, reinterpret_cast<LPARAM>(&th));
		std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::CreateFromNativeHDC(hdc));
		if (!gc) return;
		gc->SetAntialiasMode(wxANTIALIAS_DEFAULT);
		bool vertical = (GetWindowStyleFlag() & wxSL_VERTICAL) != 0;
		bool on = IsEnabled();
		double cx = (th.left + th.right) / 2.0, cy = (th.top + th.bottom) / 2.0;
		// trilho fino (2 px), no centro do polegar, de ponta a ponta do canal. No trackbar vertical o retângulo do canal
		// pode vir "deitado" (extensão em left/right): usa o eixo mais longo
		double thick = std::max(2.0, double(FromDIP(2)));
		wxColour track = Blend(bg, p.text2, 0.38);
		gc->SetPen(*wxTRANSPARENT_PEN);
		gc->SetBrush(wxBrush(on ? track : Blend(bg, p.text2, 0.18)));
		if (vertical) {
			bool lying = (ch.right - ch.left) > (ch.bottom - ch.top);
			double y0 = lying ? ch.left : ch.top, y1 = lying ? ch.right : ch.bottom;
			gc->DrawRoundedRectangle(cx - thick / 2, y0, thick, y1 - y0, thick / 2);
		}
		else gc->DrawRoundedRectangle(ch.left, cy - thick / 2, ch.right - ch.left, thick, thick / 2);
		// polegar redondo: text2, acento no hover ou ao arrastar
		double d = FromDIP(12);
		wxColour fill = !on ? Blend(bg, p.text2, 0.35) : (hover || dragging) ? p.accent : p.text2;
		gc->SetBrush(wxBrush(fill));
		gc->DrawEllipse(cx - d / 2, cy - d / 2, d, d);
		if (HasFocus() && on) {
			gc->SetPen(wxPen(p.accent, 1));
			gc->SetBrush(*wxTRANSPARENT_BRUSH);
			gc->DrawEllipse(cx - d / 2 - 2, cy - d / 2 - 2, d + 4, d + 4);
		}
	}

	bool hover = false, dragging = false;
	int theme_listener = 0;
};
}

wxSlider *MakeSlider(wxWindow *parent, wxWindowID id, int value, int min, int max, long style) {
	if (!theme::Modern()) return new wxSlider(parent, id, value, min, max, wxDefaultPosition, wxDefaultSize, style);
	return new ThemedSlider(parent, id, value, min, max, style);
}

}
