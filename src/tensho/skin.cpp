// Tensho Edition: aparência suave dos controles (ver skin.h).

#include "skin.h"
#include "icons.h"
#include "theme.h"

#include <algorithm>
#include <memory>
#include <windows.h>
#include <commctrl.h>

#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/font.h>
#include <wx/fontenum.h>
#include <wx/graphics.h>
#include <wx/panel.h>
#include <wx/radiobut.h>
#include <wx/sizer.h>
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
	case CDDS_PREPAINT:
		*result = CDRF_NOTIFYITEMDRAW;
		return true;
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
	if (!command.empty()) return wxSize(FromDIP(32), FromDIP(30));
	wxSize t = GetTextExtent(text);
	return wxSize(t.x + FromDIP(20), std::max(t.y + FromDIP(10), FromDIP(28)));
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
		dc.SetTextForeground(IsEnabled() ? p.text : p.text2);
		wxSize t = dc.GetTextExtent(text);
		dc.DrawText(text, (sz.x - t.x) / 2, (sz.y - t.y) / 2);
	}
}

// ---- Field -------------------------------------------------------------------------------------------------------

namespace {
class FieldBox final : public wxPanel {
public:
	FieldBox(wxWindow *parent, wxWindow *ctrl, int min_height, bool mono)
	: wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxFULL_REPAINT_ON_RESIZE), ctrl(ctrl) {
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		ctrl->Reparent(this);
		if (mono) {
			wxFont f = ctrl->GetFont();
			for (const char *face : {"Cascadia Mono", "Consolas"}) {
				if (wxFontEnumerator::IsValidFacename(face)) { f.SetFaceName(face); break; }
			}
			ctrl->SetFont(f);
		}
		auto *s = new wxBoxSizer(wxHORIZONTAL);
		s->Add(ctrl, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, FromDIP(6));
		SetSizer(s);
		SetMinSize(wxSize(-1, min_height));
		Bind(wxEVT_PAINT, &FieldBox::OnPaint, this);
		auto focus = [this](wxFocusEvent &e) { e.Skip(); CallAfter([this] { Refresh(); }); };
		Bind(wxEVT_CHILD_FOCUS, [this](wxChildFocusEvent &e) { e.Skip(); Refresh(); });
		ctrl->Bind(wxEVT_SET_FOCUS, focus);
		ctrl->Bind(wxEVT_KILL_FOCUS, focus);
		Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &) { this->ctrl->SetFocus(); });
		Apply();
		theme_listener = theme::AddListener([this] { Apply(); });
	}
	~FieldBox() override { theme::RemoveListener(theme_listener); }

private:
	void Apply() {
		auto const& p = theme::Ui();
		SetBackgroundColour(p.surface);
		ctrl->SetBackgroundColour(p.surface2);
		ctrl->SetForegroundColour(p.text);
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
		dc.SetBackground(wxBrush(p.surface));
		dc.Clear();
		if (Focused()) dc.SetPen(wxPen(p.accent, 1));
		else dc.SetPen(*wxTRANSPARENT_PEN);
		dc.SetBrush(wxBrush(p.surface2));
		dc.DrawRoundedRectangle(0, 0, sz.x, sz.y, FromDIP(6));
	}

	wxWindow *ctrl;
	int theme_listener = 0;
};
}

wxWindow *Field(wxWindow *ctrl, int min_height, bool monospace) {
	ctrl->SetWindowStyleFlag((ctrl->GetWindowStyleFlag() & ~wxBORDER_MASK) | wxBORDER_NONE);
	return new FieldBox(ctrl->GetParent(), ctrl, min_height, monospace);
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
		dc.SetBrush(wxBrush(p.surface2));
		dc.DrawRoundedRectangle(0, 0, sz.x, sz.y, FromDIP(6));
		int half = sz.x / 2, pad = FromDIP(2);
		dc.SetFont(GetFont());
		for (int i = 0; i < 2; ++i) {
			wxRect seg(i * half, 0, i ? sz.x - half : half, sz.y);
			bool on = radios[i]->GetValue(), enabled = radios[i]->IsEnabled();
			if (on) {
				dc.SetBrush(wxBrush(Blend(p.surface2, p.accent, 0.30)));
				dc.DrawRoundedRectangle(seg.Deflate(pad), FromDIP(5));
			}
			dc.SetTextForeground(!enabled ? Blend(p.surface2, p.text2, 0.6) : on ? p.text : p.text2);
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

}
