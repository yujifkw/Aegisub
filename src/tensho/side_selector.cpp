// Tensho Edition: seletor "Aegisub | YouTube" (ver side_selector.h).

#include "side_selector.h"

#include "preview_panel.h"
#include "theme.h"

#include "include/aegisub/context.h"

#include <wx/control.h>
#include <wx/dcclient.h>
#include <wx/dcgraph.h>
#include <wx/intl.h>

#include <algorithm>

namespace tensho {

namespace {

class SideSelector final : public wxControl {
	agi::Context *context;
	wxWindow *box;
	int theme_listener = 0;
	int hover = -1;   ///< segmento sob o mouse (0 = Aegisub, 1 = YouTube)
	wxString labels[2];

	int Radius() const { return FromDIP(6); }
	int Pad() const { return FromDIP(7); }

	wxSize DoGetBestSize() const override {
		wxClientDC dc(const_cast<SideSelector *>(this));
		dc.SetFont(GetFont());
		int w = std::max(dc.GetTextExtent(labels[0]).x, dc.GetTextExtent(labels[1]).x) + 2 * Pad();
		int h = dc.GetCharHeight() + FromDIP(10);
		return wxSize(2 * w + FromDIP(4), h);
	}

	/// Segmento de uma posição x (ou -1).
	int SegmentAt(wxPoint p) const {
		wxSize s = GetClientSize();
		if (p.x < 0 || p.y < 0 || p.x >= s.x || p.y >= s.y) return -1;
		return p.x < s.x / 2 ? 0 : 1;
	}

	PreviewPanel *Panel() const { return PreviewPanel::Get(context); }

	bool Active() const {
		auto *p = Panel();
		return p && p->IsAlternate();
	}

	void UpdateTip() {
		SetToolTip(Active()
			? _("Switch between the Aegisub video and the YouTube preview (F5)")
			: _("The player switch only works in the alternating mode (Shift+F5 changes the mode)"));
	}

	void OnPaint(wxPaintEvent &) {
		wxPaintDC bdc(this);
		wxGCDC dc(bdc);
		theme::Palette const& p = theme::Ui();
		wxSize sz = GetClientSize();
		dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
		dc.Clear();

		auto *panel = Panel();
		bool enabled = Active();
		int side = panel && panel->IsYoutubeSide() ? 1 : 0;
		int r = Radius();

		wxRect track(0, 0, sz.x, sz.y);
		dc.SetPen(wxPen(p.border_solid, 1));
		dc.SetBrush(wxBrush(p.surface2));
		dc.DrawRoundedRectangle(track.Deflate(0, 0), r);

		int half = sz.x / 2;
		wxRect seg(side == 0 ? 2 : half, 2, (side == 0 ? half : sz.x - half) - 2, sz.y - 4);
		dc.SetPen(*wxTRANSPARENT_PEN);
		dc.SetBrush(wxBrush(enabled ? p.accent : p.border_solid));
		dc.DrawRoundedRectangle(seg, r - 2);

		if (enabled && hover >= 0 && hover != side) {
			wxRect h(hover == 0 ? 2 : half, 2, (hover == 0 ? half : sz.x - half) - 2, sz.y - 4);
			dc.SetBrush(wxBrush(p.surface));
			dc.DrawRoundedRectangle(h, r - 2);
		}

		dc.SetFont(GetFont());
		for (int i = 0; i < 2; ++i) {
			wxRect cell(i == 0 ? 0 : half, 0, i == 0 ? half : sz.x - half, sz.y);
			wxColour c = (i == side) ? (enabled ? wxColour(255, 255, 255) : p.text) : (enabled ? p.text2 : p.text2);
			dc.SetTextForeground(c);
			wxSize te = dc.GetTextExtent(labels[i]);
			dc.DrawText(labels[i], cell.x + (cell.width - te.x) / 2, cell.y + (cell.height - te.y) / 2);
		}
	}

	void OnMouse(wxMouseEvent &e) {
		int seg = Active() ? SegmentAt(e.GetPosition()) : -1;
		if (e.Leaving()) seg = -1;
		if (seg != hover) { hover = seg; Refresh(false); }
		if (e.LeftDown() && seg >= 0) {
			if (auto *p = Panel()) p->SetSide(seg == 1);
		}
		e.Skip(false);
	}

public:
	SideSelector(wxWindow *parent, agi::Context *context)
	: wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
	, context(context)
	, box(parent)
	{
		labels[0] = _("Aegisub");
		labels[1] = _("YouTube");
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		Bind(wxEVT_PAINT, &SideSelector::OnPaint, this);
		Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) {});
		Bind(wxEVT_LEFT_DOWN, &SideSelector::OnMouse, this);
		Bind(wxEVT_MOTION, &SideSelector::OnMouse, this);
		Bind(wxEVT_LEAVE_WINDOW, &SideSelector::OnMouse, this);
		theme_listener = theme::AddListener([this] { Refresh(); });
		SetMinSize(GetBestSize());
		UpdateTip();
	}

	~SideSelector() override {
		theme::RemoveListener(theme_listener);
		PreviewPanel::UnregisterBox(context, box);
	}

	/// O teclado continua com o Aegisub: o seletor nunca pega o foco.
	bool AcceptsFocus() const override { return false; }

	void Changed() {
		if (!Active()) hover = -1;
		UpdateTip();
		Refresh(false);
	}
};

}

wxWindow *CreateSideSelector(wxWindow *box, agi::Context *context, wxWindow *display) {
	auto *sel = new SideSelector(box, context);
	PreviewPanel::RegisterBox(context, box, display, [sel] { sel->Changed(); });
	return sel;
}

}
