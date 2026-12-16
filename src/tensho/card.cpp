// Tensho Edition: cartões (ver card.h).

#include "card.h"
#include "theme.h"

#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/panel.h>
#include <wx/sizer.h>

namespace tensho {

namespace {

class Card final : public wxPanel {
	wxWindow *content = nullptr;
	wxSizerItem *item = nullptr;
	int theme_listener = 0;

	int Gap() const { return theme::Modern() ? FromDIP(3) : 0; }
	int Inner() const { return theme::Modern() ? FromDIP(4) : 0; }   // borda de 1 px + respiro interno

	/// Fundo dos painéis dentro do cartão: `surface`, para não aparecer uma caixa de outra cor.
	void Tint(wxWindow *w) {
		for (wxWindow *child : w->GetChildren()) {
			if (dynamic_cast<wxPanel *>(child) && !dynamic_cast<Card *>(child)) {
				child->SetBackgroundColour(theme::Ui().surface);
				Tint(child);
			}
		}
	}

	void ApplyTheme() {
		if (!content) return;
		if (theme::Modern()) {
			content->SetBackgroundColour(theme::Ui().surface);
			Tint(content);
		}
		item->SetBorder(Gap() + Inner());
		Refresh();
		if (GetParent()) GetParent()->Layout();
	}

	void OnPaint(wxPaintEvent &) {
		wxAutoBufferedPaintDC bdc(this);
		wxGCDC dc(bdc);
		wxSize sz = GetClientSize();
		if (!theme::Modern()) {
			dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
			dc.Clear();
			return;
		}
		theme::Palette const& p = theme::Ui();
		dc.SetBackground(wxBrush(p.window));
		dc.Clear();
		int g = Gap();
		dc.SetPen(wxPen(p.border_solid, 1));
		dc.SetBrush(wxBrush(p.surface));
		dc.DrawRectangle(wxRect(g, g, sz.x - 2 * g, sz.y - 2 * g));   // 2.6: cartões retos
	}

public:
	explicit Card(wxWindow *parent) : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL | wxCLIP_CHILDREN | wxFULL_REPAINT_ON_RESIZE) {
		SetName("tensho-card");   // 2.10: os testes de fumaça medem os cartões por este nome
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		Bind(wxEVT_PAINT, &Card::OnPaint, this);
		theme_listener = theme::AddListener([this] { ApplyTheme(); });
	}

	~Card() override { theme::RemoveListener(theme_listener); }

	void SetContent(wxWindow *w) {
		content = w;
		auto *sizer = new wxBoxSizer(wxVERTICAL);
		item = sizer->Add(w, 1, wxEXPAND | wxALL, Gap() + Inner());
		SetSizer(sizer);
		if (theme::Modern()) {
			w->SetBackgroundColour(theme::Ui().surface);
			Tint(w);
		}
	}
};

}

wxWindow *Wrap(wxWindow *w) {
	auto *card = new Card(w->GetParent());
	w->Reparent(card);
	card->SetContent(w);
	return card;
}

wxWindow *CardOf(wxWindow *w) {
	wxWindow *p = w ? w->GetParent() : nullptr;
	return p && dynamic_cast<Card *>(p) ? p : w;
}

void FollowWindowColour(wxWindow *panel) {
	auto apply = [panel] {
		if (theme::Modern()) panel->SetBackgroundColour(theme::Ui().window);
		panel->Refresh();
	};
	apply();
	int id = theme::AddListener(apply);
	panel->Bind(wxEVT_DESTROY, [panel, id](wxWindowDestroyEvent &e) {
		if (e.GetEventObject() == panel) theme::RemoveListener(id);
		e.Skip();
	});
}

int OuterMargin() { return theme::Modern() ? 3 : 0; }

void RelayoutAbove(wxWindow *w) {
	if (!w || !dynamic_cast<Card *>(w->GetParent())) return;
	for (wxWindow *p = w; p; p = p->GetParent()) {
		p->InvalidateBestSize();
		if (p->IsTopLevel()) break;
	}
	for (wxWindow *p = w->GetParent(); p; p = p->GetParent()) {
		p->Layout();
		if (p->IsTopLevel()) break;
	}
}

}
