// Tensho Edition: botão da velocidade de reprodução (ver speed_button.h).

#include "speed_button.h"

#include "theme.h"

#include "include/aegisub/context.h"
#include "video_controller.h"

#include <libaegisub/signal.h>

#include <wx/control.h>
#include <wx/dcclient.h>
#include <wx/dcgraph.h>
#include <wx/intl.h>
#include <wx/menu.h>

#include <cmath>
#include <iterator>

namespace tensho {

namespace {

wxString Label(int percent) { return wxString::Format("%gx", percent / 100.0); }

class SpeedButton final : public wxControl {
	agi::Context *context;
	agi::signal::Connection speed_slot;
	int theme_listener = 0;
	bool hover = false;

	int Percent() const { return static_cast<int>(std::lround(context->videoController->GetSpeed() * 100)); }

	wxSize DoGetBestSize() const override {
		wxClientDC dc(const_cast<SpeedButton *>(this));
		dc.SetFont(GetFont());
		return wxSize(dc.GetTextExtent("1.75x").x + FromDIP(16), dc.GetCharHeight() + FromDIP(10));
	}

	void OnPaint(wxPaintEvent &) {
		wxPaintDC bdc(this);
		wxGCDC dc(bdc);
		theme::Palette const& p = theme::Ui();
		wxSize sz = GetClientSize();
		int percent = Percent();
		dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
		dc.Clear();
		// fora do 1x o botão acende: a velocidade vale também para o áudio
		dc.SetPen(wxPen(percent != 100 ? p.accent : p.border_solid, 1));
		dc.SetBrush(wxBrush(hover ? p.surface : p.surface2));
		dc.DrawRoundedRectangle(wxRect(sz), FromDIP(6));
		dc.SetFont(GetFont());
		dc.SetTextForeground(percent != 100 ? p.accent : (hover ? p.text : p.text2));
		wxString text = Label(percent);
		wxSize te = dc.GetTextExtent(text);
		dc.DrawText(text, (sz.x - te.x) / 2, (sz.y - te.y) / 2);
	}

	void ShowMenu() {
		wxMenu menu;
		int current = Percent();
		for (size_t i = 0; i < std::size(kSpeeds); ++i)
			menu.AppendRadioItem(static_cast<int>(i) + 1, Label(kSpeeds[i]))->Check(kSpeeds[i] == current);
		int id = GetPopupMenuSelectionFromUser(menu, wxPoint(0, GetClientSize().y));
		if (id >= 1 && id <= static_cast<int>(std::size(kSpeeds)))
			context->videoController->SetSpeed(kSpeeds[id - 1] / 100.0);
	}

public:
	SpeedButton(wxWindow *parent, agi::Context *context)
	: wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
	, context(context)
	{
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		SetToolTip(_("Playback speed (video, audio and YouTube preview). Scroll to change, middle click for 1x."));
		Bind(wxEVT_PAINT, &SpeedButton::OnPaint, this);
		Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) {});
		Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &) { ShowMenu(); });
		Bind(wxEVT_MIDDLE_DOWN, [this](wxMouseEvent &) { this->context->videoController->SetSpeed(1); });
		Bind(wxEVT_MOUSEWHEEL, [this](wxMouseEvent &e) {
			this->context->videoController->SetSpeed(NextSpeed(Percent(), e.GetWheelRotation()) / 100.0);
		});
		Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent &) { hover = true; Refresh(false); });
		Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &) { hover = false; Refresh(false); });
		speed_slot = context->videoController->AddSpeedChangeListener([this](double) { Refresh(false); });
		theme_listener = theme::AddListener([this] { Refresh(); });
		SetMinSize(GetBestSize());
	}

	~SpeedButton() override { theme::RemoveListener(theme_listener); }

	/// O teclado continua com o Aegisub: o botão nunca pega o foco.
	bool AcceptsFocus() const override { return false; }
};

}

wxWindow *CreateSpeedButton(wxWindow *parent, agi::Context *context) { return new SpeedButton(parent, context); }

}
