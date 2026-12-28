// Tensho Edition: painel lateral (ver sidebar.h).

#include "sidebar.h"
#include "sidebar_core.h"

#include "card.h"
#include "icons.h"
#include "lua_ui.h"
#include "skin.h"
#include "theme.h"

#include "auto4_base.h"
#include "base_grid.h"
#include "command/command.h"
#include "include/aegisub/context.h"
#include "include/aegisub/hotkey.h"
#include "options.h"

#include <libaegisub/exception.h>
#include <libaegisub/option.h>
#include <libaegisub/path.h>
#include <libaegisub/signal.h>

#include <wx/radiobut.h>
#include <wx/app.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/frame.h>
#include <wx/graphics.h>
#include <wx/intl.h>
#include <wx/menu.h>
#include <wx/panel.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/tooltip.h>
#include <wx/utils.h>
#include <wx/weakref.h>
#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#endif

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>

namespace tensho::sidebar {

namespace {

constexpr const char *kFavoritesOpt = "Tensho/Favorites";
constexpr const char *kVisibleOpt = "Tensho/Sidebar/Visible";
constexpr const char *kCollapsedOpt = "Tensho/Sidebar/Collapsed";
constexpr const char *kSettingsOpenOpt = "Tensho/Sidebar/Settings Open";
constexpr int kExpandedWidth = 230;    // px lógicos, com o cartão
constexpr int kCollapsedWidth = 44;

// ---- opções ----
bool OptBool(const char *name, bool fallback) {
	try { return OPT_GET(name)->GetBool(); }
	catch (agi::Exception const&) { return fallback; }
}

std::vector<std::string> ReadList(const char *opt) {
	std::vector<std::string> out;
	try {
		for (auto const& s : OPT_GET(opt)->GetListString())
			if (!s.empty() && std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
	}
	catch (agi::Exception const&) { }
	return out;
}

/// Grava na hora. Uma lista vazia vira {""}: o formato das opções não aceita array vazio.
void WriteList(const char *opt, std::vector<std::string> list) {
	if (list.empty()) list.push_back("");
	try {
		OPT_SET(opt)->SetListString(std::move(list));
		config::opt->Flush();
	}
	catch (agi::Exception const&) { }
}

std::string EnvVar(const char *name) {
	const char *v = getenv(name);
	return v ? v : "";
}

void Diag(std::string const& text) {
	std::string f = EnvVar("TENSHO_PREVIEW_DIAG");
	if (f.empty()) return;
	std::ofstream out(f, std::ios::app | std::ios::binary);
	out << "[sidebar] " << text << "\n";
}

wxString StripAmp(wxString s) {
	s.Replace("&&", "\x01");
	s.Replace("&", "");
	s.Replace("\x01", "&");
	return s;
}

bool Exists(std::string const& id) {
	try { cmd::get(id); return true; }
	catch (agi::Exception const&) { return false; }
}

wxColour WithAlpha(wxColour c, unsigned char a) { return wxColour(c.Red(), c.Green(), c.Blue(), a); }

// ---- tensho_global.conf ----
std::filesystem::path ConfPath() { return std::filesystem::path(config::path->Decode("?user/tensho_global.conf").wstring()); }

std::string ReadConf() {
	std::ifstream in(ConfPath(), std::ios::binary);
	if (!in) return "";
	std::ostringstream ss;
	ss << in.rdbuf();
	return ss.str();
}

bool WriteConf(std::string const& content) {
	std::ofstream out(ConfPath(), std::ios::binary | std::ios::trunc);
	if (!out) return false;
	out.write(content.data(), static_cast<std::streamsize>(content.size()));
	return static_cast<bool>(out);
}

std::string SavedKey() {
	auto v = ConfGet(ReadConf(), kLicenseConfKey);
	return v ? Trim(*v) : std::string();
}

/// Teclas do atalho de um comando ("Alt-1" -> "Alt 1"), do contexto que o tiver.
std::string ShortcutText(std::string const& id) {
	for (const char *c : {"Default", "Subtitle Grid", "Video", "Audio", "Subtitle Edit Box", "Always"}) {
		try {
			std::string_view s = hotkey::get_hotkey_str_first(c, id);
			if (!s.empty()) {
				std::string t(s);
				for (auto& ch : t) if (ch == '-') ch = ' ';
				return t;
			}
		}
		catch (...) { }
	}
	return {};
}

std::vector<std::string> ToolIds() {
	std::vector<std::string> out;
	for (std::string_view name : cmd::get_registered_commands())
		if (!ToolMacro(name).empty()) out.emplace_back(name);
	return out;
}

struct Row {
	bool header = false;
	wxString text;           // cabeçalho
	std::string id;
	wxString name;
	std::string chip;        // "Alt 1"
	bool locked = false;
	wxBitmapBundle icon;
};

// ---- lista própria, com rolagem sem barra nativa (a recolhida só tem 44 px) ----
class SideList final : public wxWindow {
public:
	std::function<void(int)> on_activate;
	std::function<void(int, wxPoint)> on_context;
	bool collapsed = false;
	bool end_shadow = false;   ///< 2.7: Configurações aberta: sombra no fim da lista, separando-a do cartão de baixo

	explicit SideList(wxWindow *parent) : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxCLIP_CHILDREN) {
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		Bind(wxEVT_PAINT, &SideList::OnPaint, this);
		Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) { });
		Bind(wxEVT_SIZE, [this](wxSizeEvent &e) { Clamp(); Refresh(); e.Skip(); });
		Bind(wxEVT_MOTION, &SideList::OnMotion, this);
		Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &) { if (!drag) SetHover(-1); });
		Bind(wxEVT_LEFT_DOWN, &SideList::OnLeftDown, this);
		Bind(wxEVT_LEFT_UP, [this](wxMouseEvent &) { if (drag) { drag = false; if (HasCapture()) ReleaseMouse(); } });
		Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent &) { drag = false; });
		Bind(wxEVT_RIGHT_DOWN, &SideList::OnRightDown, this);
		Bind(wxEVT_MOUSEWHEEL, &SideList::OnWheel, this);
		// o foco não fica aqui: volta para quem o tinha (grade ou caixa de edição)
		Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent &e) {
			wxWindow *prev = e.GetWindow();
			if (focus_fallback && (!prev || prev == this || IsDescendant(prev))) focus_fallback->SetFocus();
			else if (prev) prev->SetFocus();
			e.Skip(false);
		});
	}

	bool AcceptsFocus() const override { return false; }

	wxWindow *focus_fallback = nullptr;

	void SetRows(std::vector<Row> r) {
		rows = std::move(r);
		hover = -1;
		Clamp();
		Refresh();
	}
	std::vector<Row> const& Rows() const { return rows; }
	int ScrollY() const { return scroll; }

	int RowHeight(size_t i) const {
		if (rows[i].header) return collapsed ? FromDIP(14) : FromDIP(28);
		return FromDIP(32);
	}
	int TotalHeight() const {
		int t = 0;
		for (size_t i = 0; i < rows.size(); ++i) t += RowHeight(i);
		return t + FromDIP(6);
	}
	int RowTop(int row) const {
		int t = 0;
		for (int i = 0; i < row; ++i) t += RowHeight(i);
		return t - scroll;
	}

private:
	std::vector<Row> rows;
	int scroll = 0;
	int hover = -1;
	bool drag = false;
	int drag_y = 0, drag_scroll = 0;

	int MaxScroll() const { return std::max(0, TotalHeight() - GetClientSize().y); }
	void Clamp() { scroll = std::clamp(scroll, 0, MaxScroll()); }

	int RowAt(int y) const {
		int top = -scroll;
		for (size_t r = 0; r < rows.size(); ++r) {
			int h = RowHeight(r);
			if (y >= top && y < top + h) return static_cast<int>(r);
			top += h;
		}
		return -1;
	}

	void SetHover(int r) {
		if (r >= 0 && rows[r].header) r = -1;
		if (r == hover) return;
		hover = r;
		if (r < 0) UnsetToolTip();
		else {
			wxString tip = rows[r].name;
			if (!rows[r].chip.empty()) tip += " (" + wxString::FromUTF8(rows[r].chip) + ")";
			if (rows[r].locked) tip += " - " + _("needs a license key");
			SetToolTip(tip);
		}
		Refresh();
	}

	wxRect Thumb() const {
		int total = TotalHeight(), view = GetClientSize().y;
		if (total <= view) return wxRect();
		int h = std::max(FromDIP(24), view * view / total);
		int y = (view - h) * scroll / std::max(1, total - view);
		return wxRect(GetClientSize().x - FromDIP(5), y, FromDIP(4), h);
	}

	void OnMotion(wxMouseEvent &e) {
		if (drag) {
			int total = TotalHeight(), view = GetClientSize().y;
			wxRect t = Thumb();
			int track = std::max(1, view - t.height);
			scroll = drag_scroll + (e.GetY() - drag_y) * (total - view) / track;
			Clamp();
			Refresh();
			return;
		}
		SetHover(RowAt(e.GetY()));
	}

	void OnLeftDown(wxMouseEvent &e) {
		wxRect t = Thumb();
		if (!t.IsEmpty() && e.GetX() >= t.x - FromDIP(4) && e.GetY() >= t.y && e.GetY() < t.y + t.height) {
			drag = true;
			drag_y = e.GetY();
			drag_scroll = scroll;
			CaptureMouse();
			return;
		}
		int r = RowAt(e.GetY());
		if (r >= 0 && !rows[r].header && on_activate) on_activate(r);
	}

	void OnRightDown(wxMouseEvent &e) {
		int r = RowAt(e.GetY());
		if (r >= 0 && !rows[r].header && on_context) on_context(r, e.GetPosition());
	}

	void OnWheel(wxMouseEvent &e) {
		int lines = e.GetWheelRotation() / std::max(1, e.GetWheelDelta());
		scroll -= lines * FromDIP(48);
		Clamp();
		SetHover(RowAt(ScreenToClient(wxGetMousePosition()).y));
		Refresh();
	}

	void DrawChip(wxGCDC &dc, wxString const& text, int right, int cy, wxFont const& font, int *width) {
		auto const& pal = theme::Ui();
		dc.SetFont(font);
		wxSize ts = dc.GetTextExtent(text);
		int w = ts.x + FromDIP(12), h = FromDIP(20);
		int x = right - w;
		dc.SetPen(wxPen(pal.border_solid, 1));
		dc.SetBrush(wxBrush(pal.surface));
		dc.DrawRoundedRectangle(x, cy - h / 2, w, h, FromDIP(5));
		dc.SetTextForeground(pal.text2);
		dc.DrawText(text, x + FromDIP(6), cy - ts.y / 2);
		*width = w;
	}

	void DrawBundle(wxGCDC &dc, wxBitmapBundle const& b, int x, int cy) {
		if (!b.IsOk()) return;
		wxBitmap bmp = b.GetBitmapFor(this);
		if (bmp.IsOk()) dc.DrawBitmap(bmp, x, cy - bmp.GetLogicalHeight() / 2, true);
	}

	void DrawRow(wxGCDC &dc, size_t r, int top, int h, int width) {
		auto const& pal = theme::Ui();
		Row const& row = rows[r];
		wxFont base = GetFont();
		if (row.header) {
			if (collapsed) {
				dc.SetPen(wxPen(pal.border_solid, 1));
				dc.DrawLine(FromDIP(8), top + h / 2, width - FromDIP(8), top + h / 2);
				return;
			}
			wxFont f = base;
			f.SetPointSize(std::max(7, base.GetPointSize() - 1));
			f.SetWeight(wxFONTWEIGHT_SEMIBOLD);
			dc.SetFont(f);
			dc.SetTextForeground(pal.text2);
			wxSize ts = dc.GetTextExtent(row.text);
			dc.DrawText(row.text, FromDIP(12), top + h - ts.y - FromDIP(3));
			return;
		}
		int cy = top + h / 2;
		if (static_cast<int>(r) == hover) {
			dc.SetPen(*wxTRANSPARENT_PEN);
			dc.SetBrush(wxBrush(WithAlpha(pal.text, 26)));
			dc.DrawRoundedRectangle(FromDIP(8), top + FromDIP(1), width - FromDIP(16) - (Thumb().IsEmpty() ? 0 : FromDIP(4)), h - FromDIP(2), FromDIP(6));
		}
		int isz = FromDIP(18);
		if (collapsed) {
			int x = (width - isz) / 2;
			DrawBundle(dc, row.icon, x, cy);
			if (row.locked) {
				wxBitmapBundle lock = icons::ById("lock", 11, pal.accent);
				DrawBundle(dc, lock, x + isz - FromDIP(6), cy + FromDIP(6));
			}
			return;
		}
		DrawBundle(dc, row.icon, FromDIP(12), cy);
		int right = width - FromDIP(10) - (Thumb().IsEmpty() ? 0 : FromDIP(4));
		wxFont smallf = base;
		smallf.SetPointSize(std::max(7, base.GetPointSize() - 1));
		if (row.locked) {
			wxBitmapBundle lock = icons::ById("lock", 16, pal.text, pal.text2);
			DrawBundle(dc, lock, right - FromDIP(16), cy);
			right -= FromDIP(22);
		}
		else if (!row.chip.empty()) {
			int cw = 0;
			DrawChip(dc, wxString::FromUTF8(row.chip), right, cy, smallf, &cw);
			right -= cw + FromDIP(6);
		}
		int left = FromDIP(12) + isz + FromDIP(10);
		dc.SetClippingRegion(wxRect(left, top, std::max(0, right - left), h));
		dc.SetFont(base);
		dc.SetTextForeground(row.locked ? pal.text2 : pal.text);
		wxSize ts = dc.GetTextExtent(row.name);
		dc.DrawText(row.name, left, cy - ts.y / 2);
		dc.DestroyClippingRegion();
	}

	void OnPaint(wxPaintEvent &) {
		wxAutoBufferedPaintDC bdc(this);
		wxGCDC dc(bdc);
		auto const& pal = theme::Ui();
		dc.SetBackground(wxBrush(pal.surface));
		dc.Clear();
		wxSize sz = GetClientSize();
		int y = -scroll;
		for (size_t r = 0; r < rows.size(); ++r) {
			int h = RowHeight(r);
			if (y + h > 0 && y < sz.y) DrawRow(dc, r, y, h, sz.x);
			y += h;
		}
		wxRect t = Thumb();
		if (!t.IsEmpty()) {
			dc.SetPen(*wxTRANSPARENT_PEN);
			dc.SetBrush(wxBrush(WithAlpha(pal.text2, 110)));
			dc.DrawRoundedRectangle(t, FromDIP(2));
		}
		if (end_shadow) {
			int h = FromDIP(10);
			bdc.GradientFillLinear(wxRect(0, sz.y - h, sz.x, h), pal.surface, skin::Blend(pal.surface, wxColour(0, 0, 0), theme::IsDark() ? 0.45 : 0.12), wxSOUTH);
		}
	}
};

// ---- cabeçalho: título e botão de recolher ----
class Header final : public wxWindow {
public:
	std::function<void()> on_toggle;
	bool collapsed = false;

	explicit Header(wxWindow *parent) : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE) {
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		SetMinSize(wxSize(-1, FromDIP(40)));
		Bind(wxEVT_PAINT, &Header::OnPaint, this);
		Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) { });
		Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &e) { if (ButtonRect().Contains(e.GetPosition()) && on_toggle) on_toggle(); });
		Bind(wxEVT_MOTION, [this](wxMouseEvent &e) {
			bool in = ButtonRect().Contains(e.GetPosition());
			if (in != hover) { hover = in; SetCursor(in ? wxCursor(wxCURSOR_HAND) : wxNullCursor); Refresh(); }
		});
		Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &) { if (hover) { hover = false; Refresh(); } });
		Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent &e) {
			if (e.GetWindow() && e.GetWindow() != this) e.GetWindow()->SetFocus();
			e.Skip(false);
		});
	}

	bool AcceptsFocus() const override { return false; }

	void UpdateTip() { SetToolTip(collapsed ? _("Expand panel") : _("Collapse panel")); }

private:
	bool hover = false;

	wxRect ButtonRect() const {
		int s = FromDIP(28);
		wxSize sz = GetClientSize();
		int x = collapsed ? (sz.x - s) / 2 : sz.x - s - FromDIP(8);
		return wxRect(x, (sz.y - s) / 2, s, s);
	}

	void OnPaint(wxPaintEvent &) {
		wxAutoBufferedPaintDC bdc(this);
		wxGCDC dc(bdc);
		auto const& pal = theme::Ui();
		dc.SetBackground(wxBrush(pal.surface));
		dc.Clear();
		wxSize sz = GetClientSize();
		if (!collapsed) {
			wxFont f = GetFont();
			f.SetWeight(wxFONTWEIGHT_SEMIBOLD);
			dc.SetFont(f);
			dc.SetTextForeground(pal.text);
			wxSize ts = dc.GetTextExtent("Tensho");
			dc.DrawText("Tensho", FromDIP(12), (sz.y - ts.y) / 2);
		}
		wxRect b = ButtonRect();
		if (hover) {
			dc.SetPen(*wxTRANSPARENT_PEN);
			dc.SetBrush(wxBrush(WithAlpha(pal.text, 26)));
			dc.DrawRoundedRectangle(b, FromDIP(6));
		}
		wxBitmapBundle ic = icons::ById(collapsed ? "layout-sidebar-right-expand" : "layout-sidebar-right-collapse", 18, pal.text, pal.text2);
		if (ic.IsOk()) {
			wxBitmap bmp = ic.GetBitmapFor(this);
			if (bmp.IsOk()) dc.DrawBitmap(bmp, b.x + (b.width - bmp.GetLogicalWidth()) / 2, b.y + (b.height - bmp.GetLogicalHeight()) / 2, true);
		}
		dc.SetPen(wxPen(pal.border_solid, 1));
		dc.DrawLine(0, sz.y - 1, sz.x, sz.y - 1);
	}
};

// ---- subtítulo de grupo ("TENSHOSCRIPTS", "LICENÇA"): pequeno, em caixa alta, `text2` ----
// 2.11: wxString::Upper usa o locale "C" e deixa o "ç" minúsculo ("LICENçA"): no Windows, a caixa alta vem do sistema.
wxString UpperText(wxString const& text) {
#ifdef __WXMSW__
	std::wstring w = text.ToStdWstring();
	if (!w.empty()) CharUpperBuffW(&w[0], static_cast<DWORD>(w.size()));
	return wxString(w);
#else
	return text.Upper();
#endif
}

wxStaticText *MakeGroupTitle(wxWindow *parent, wxString const& text) {
	auto *t = new wxStaticText(parent, wxID_ANY, UpperText(text));
	wxFont f = t->GetFont();
	f.SetPointSize(std::max(7, f.GetPointSize() - 1));
	f.SetWeight(wxFONTWEIGHT_SEMIBOLD);
	t->SetFont(f);
	return t;
}

// ---- linha de lista com ícone e seta ("Preferências do Aegisub…"), na mesma margem da lista de ferramentas ----
class NavRow final : public wxControl {
public:
	NavRow(wxWindow *parent, const char *icon, wxString const& label)
	: wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxTAB_TRAVERSAL), icon(icon) {
		SetLabel(label);
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		Bind(wxEVT_PAINT, &NavRow::OnPaint, this);
		Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) { });
		Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent &) { hover = true; Refresh(); });
		Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &) { hover = false; pressed = false; Refresh(); });
		// só conta o clique que começou aqui: abrir a seção de configurações (no LEFT_DOWN do cabeçalho)
		// põe esta linha sob o cursor, e o LEFT_UP seguinte não pode abrir as Preferências sozinho
		Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &) { pressed = true; });
		Bind(wxEVT_LEFT_UP, [this](wxMouseEvent &) { if (pressed) { pressed = false; Click(); } });
		Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent &e) { Refresh(); e.Skip(); });
		Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent &e) { Refresh(); e.Skip(); });
		Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent &e) { if (e.GetKeyCode() == WXK_SPACE || e.GetKeyCode() == WXK_RETURN) Click(); else e.Skip(); });
		SetCursor(wxCursor(wxCURSOR_HAND));
	}
	bool AcceptsFocus() const override { return IsEnabled() && IsShownOnScreen(); }
	wxSize DoGetBestSize() const override { return wxSize(FromDIP(60), FromDIP(32)); }

private:
	void Click() {
		wxCommandEvent evt(wxEVT_BUTTON, GetId());
		evt.SetEventObject(this);
		ProcessWindowEvent(evt);
	}

	void OnPaint(wxPaintEvent &) {
		wxAutoBufferedPaintDC bdc(this);
		wxGCDC dc(bdc);
		auto const& pal = theme::Ui();
		wxColour bg = GetParent()->GetBackgroundColour();
		wxSize sz = GetClientSize();
		dc.SetBackground(wxBrush(bg));
		dc.Clear();
		if (hover || HasFocus()) {
			dc.SetPen(HasFocus() ? wxPen(pal.accent, 1) : *wxTRANSPARENT_PEN);
			dc.SetBrush(wxBrush(skin::Blend(bg, pal.text, 0.08)));
			dc.DrawRoundedRectangle(FromDIP(8), 0, sz.x - FromDIP(16), sz.y, FromDIP(6));
		}
		auto draw = [&](const char *id, int x) {
			wxBitmapBundle ic = icons::ById(id, 18, pal.text, pal.text2);
			if (!ic.IsOk()) return;
			wxBitmap bmp = ic.GetBitmapFor(this);
			if (bmp.IsOk()) dc.DrawBitmap(bmp, x, (sz.y - bmp.GetLogicalHeight()) / 2, true);
		};
		draw(icon.c_str(), FromDIP(12));
		wxString label = GetLabel();
		int left = FromDIP(12 + 18 + 10), right = sz.x - FromDIP(12 + 18 + 6);
		dc.SetFont(GetFont());
		dc.SetTextForeground(pal.text);
		wxSize ts = dc.GetTextExtent(label);
		dc.SetClippingRegion(wxRect(left, 0, std::max(0, right - left), sz.y));
		dc.DrawText(label, left, (sz.y - ts.y) / 2);
		dc.DestroyClippingRegion();
		draw("chevron-right", sz.x - FromDIP(12 + 18));
	}

	std::string icon;
	bool hover = false;
	bool pressed = false;
};

// ---- corpo rolável das Configurações: com pouca altura, rola por dentro e a lista de ferramentas não some ----
class ScrollBody final : public wxScrolled<wxWindow> {
public:
	int max_height = 100000;

	explicit ScrollBody(wxWindow *parent) : wxScrolled<wxWindow>(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxVSCROLL | wxCLIP_CHILDREN) {
		SetScrollRate(0, FromDIP(10));
		ShowScrollbars(wxSHOW_SB_NEVER, wxSHOW_SB_DEFAULT);
	}

	int ContentHeight() const { return GetSizer() ? GetSizer()->CalcMin().y : 0; }

	wxSize DoGetBestSize() const override { return wxSize(FromDIP(60), std::min(ContentHeight(), max_height)); }
};

// ---- rodapé: chave de licença ----
class LicenseBox final : public wxWindow {
public:
	wxTextCtrl *edit;
	wxWindow *edit_box;
	skin::GhostButton *save, *remove, *change;
	bool editing = false;   ///< com chave salva, o campo so aparece depois de "Trocar chave"
	wxStaticText *title, *status;
	std::function<void()> on_changed;
	std::function<void()> on_relayout;   ///< a altura mudou: quem contém o campo refaz o layout

	explicit LicenseBox(wxWindow *parent) : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL) {
		title = MakeGroupTitle(this, _("License"));
		edit = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(60), -1), wxTE_PROCESS_ENTER);
		edit->SetHint("TS-XXXX-XXXX-XXXX-XXXX");
		edit->SetMaxLength(40);
		skin::FieldOptions fo;
		fo.inset = true;
		edit_box = skin::Field(edit, FromDIP(28), false, fo);
		save = new skin::GhostButton(this, _("Save"));
		save->SetAccentText(true);
		remove = new skin::GhostButton(this, _("Remove"));
		remove->SetDanger(true);
		change = new skin::GhostButton(this, _("Change key"));
		status = new wxStaticText(this, wxID_ANY, "");
		auto *buttons = new wxBoxSizer(wxHORIZONTAL);
		buttons->Add(save, 0, wxRIGHT, FromDIP(6));
		buttons->Add(change, 0, wxRIGHT, FromDIP(6));
		buttons->Add(remove, 0);
		auto *s = new wxBoxSizer(wxVERTICAL);
		s->Add(title, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
		s->Add(edit_box, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(8));
		s->Add(buttons, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(8));
		s->Add(status, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP | wxBOTTOM, FromDIP(8));
		SetSizer(s);
		edit->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent &) { Save(); });
		save->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { Save(); });
		remove->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { Remove(); });
		change->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { editing = true; ShowState(false); edit->SetFocus(); });
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		Bind(wxEVT_PAINT, [this](wxPaintEvent &) {
			wxAutoBufferedPaintDC dc(this);
			dc.SetBackground(wxBrush(theme::Ui().surface2));
			dc.Clear();
		});
		Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) { });
		ApplyTheme();
		ShowState(false);
	}

	void ApplyTheme() {
		auto const& pal = theme::Ui();
		SetBackgroundColour(pal.surface2);   // o cartão das Configurações
		title->SetBackgroundColour(pal.surface2);
		title->SetForegroundColour(pal.text2);
		edit->SetBackgroundColour(pal.surface);
		edit->SetForegroundColour(pal.text);
		status->SetBackgroundColour(pal.surface2);
		status->SetForegroundColour(pal.text2);
		Refresh();
	}

	/// Mostra "Nenhuma chave" ou a chave mascarada (ou, com `error`, o texto de erro).
	void ShowState(bool error, wxString const& message = wxString()) {
		wxString text;
		if (!message.IsEmpty()) text = message;
		else {
			std::string key = SavedKey();
			text = key.empty() ? _("No key saved") : wxString::Format(_("Saved key: %s"), wxString::FromUTF8(MaskKey(key)));
		}
		status->SetForegroundColour(error ? wxColour(229, 72, 77) : (message.IsEmpty() ? theme::Ui().text2 : theme::Ui().accent));
		status->SetLabel(text);
		status->Wrap(FromDIP(kExpandedWidth - 14 - 24));   // largura fixa: o painel ainda pode nao ter tamanho aqui
		// Tensho: com a chave salva, o campo e o Salvar somem; "Trocar chave" os traz de volta
		bool has = !SavedKey().empty();
		bool show_edit = !has || editing;
		edit_box->Show(show_edit);
		save->Show(show_edit);
		change->Show(has && !editing);
		remove->Show(has);
		Layout();
		InvalidateBestSize();
		if (on_relayout) on_relayout();
		else if (GetParent()) GetParent()->Layout();
	}

	void Save() {
		std::string key = Trim(std::string(edit->GetValue().utf8_str()));
		if (!IsValidKey(key)) {
			ShowState(true, _("The key must look like TS-XXXX-XXXX-XXXX-XXXX (capital letters and numbers)."));
			return;
		}
		if (!WriteConf(ConfSet(ReadConf(), kLicenseConfKey, key))) {
			ShowState(true, _("Could not write the license file."));
			return;
		}
		edit->Clear();
		editing = false;
		ShowState(false);
		Diag("chave salva: " + MaskKey(key));
		if (on_changed) on_changed();
	}

	void Remove() {
		std::string content = ReadConf();
		if (ConfGet(content, kLicenseConfKey) && !WriteConf(ConfRemove(content, kLicenseConfKey))) {
			ShowState(true, _("Could not write the license file."));
			return;
		}
		editing = false;
		ShowState(false);
		Diag("chave removida");
		if (on_changed) on_changed();
	}
};

// ---- rodapé: Configurações (idioma, Alpha 100, atualização automática, licença, Preferências) ----
// Fechada: uma linha (engrenagem, título e seta). Aberta: vira um cartão em `surface2`, com borda de 1 px no topo,
// grupos com subtítulo em caixa alta e, se faltar altura, rolagem interna.
class SettingsBox final : public wxWindow {
public:
	LicenseBox *license = nullptr;
	std::function<void()> on_relayout;
	std::function<void()> on_changed;      ///< gravou o tensho_global.conf: recarregar os scripts
	std::function<void()> on_expand_panel; ///< com o painel recolhido, o clique no ícone abre o painel
	std::function<void()> on_preferences;

	explicit SettingsBox(wxWindow *parent) : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL) {
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		head = new Head(this);
		body = new ScrollBody(this);
		license = new LicenseBox(body);

		scripts_title = MakeGroupTitle(body, "TenshoScripts");
		lang_label = new wxStaticText(body, wxID_ANY, _("Language"));
		// 2 idiomas: controle segmentado em vez de lista suspensa (os radios ficam escondidos e mandam no estado)
		lang_pt = new wxRadioButton(body, wxID_ANY, wxString::FromUTF8("Portugu\xC3\xAAs"), wxDefaultPosition, wxDefaultSize, wxRB_GROUP);
		lang_en = new wxRadioButton(body, wxID_ANY, "English");
		lang_box = skin::Segmented(body, lang_pt, lang_en);
		alpha = new skin::Switch(body, _("Alpha as 0 to 100%"));
		update = new skin::Switch(body, _("Update automatically"));
		update->SetToolTip(_("Used by the TenshoScripts loader outside of the Edition; here the Mod updates itself."));
		prefs = new NavRow(body, "adjustments", _("Aegisub preferences..."));
		divider = new wxWindow(body, wxID_ANY, wxDefaultPosition, wxSize(-1, 1));
		divider->Bind(wxEVT_PAINT, [this](wxPaintEvent &) {
			wxPaintDC dc(divider);
			dc.SetBackground(wxBrush(theme::Ui().border_solid));
			dc.Clear();
		});

		// todas as linhas usam a mesma margem lateral da lista de ferramentas: texto a 12 DIP (os realces, a 8)
		const int m = FromDIP(12);
		auto *lrow = new wxBoxSizer(wxHORIZONTAL);
		lrow->Add(lang_label, 1, wxALIGN_CENTER_VERTICAL);
		lrow->Add(lang_box, 0, wxALIGN_CENTER_VERTICAL);
		auto *b = new wxBoxSizer(wxVERTICAL);
		b->Add(scripts_title, 0, wxLEFT | wxRIGHT | wxTOP, m);
		b->Add(lrow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, m);
		b->AddSpacer(FromDIP(4));
		b->Add(alpha, 0, wxEXPAND);
		b->Add(update, 0, wxEXPAND);
		b->Add(license, 0, wxEXPAND | wxTOP, FromDIP(4));
		b->Add(divider, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, m);
		b->AddSpacer(FromDIP(4));
		b->Add(prefs, 0, wxEXPAND | wxBOTTOM, FromDIP(8));
		body->SetSizer(b);

		auto *s = new wxBoxSizer(wxVERTICAL);
		s->Add(head, 0, wxEXPAND);
		s->Add(body, 0, wxEXPAND);
		SetSizer(s);

		head->on_click = [this] {
			if (collapsed) { OPT_SET(kSettingsOpenOpt)->SetBool(true); if (on_expand_panel) on_expand_panel(); }
			else OPT_SET(kSettingsOpenOpt)->SetBool(!Open());
		};
		open_conn = OPT_SUB(kSettingsOpenOpt, [this](agi::OptionValue const&) { Apply(); });
		license->on_relayout = [this] { Relayout(); };
		lang_pt->Bind(wxEVT_RADIOBUTTON, [this](wxCommandEvent &) { Set(kLangConfKey, "pt"); });
		lang_en->Bind(wxEVT_RADIOBUTTON, [this](wxCommandEvent &) { Set(kLangConfKey, "en"); });
		alpha->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent &) { Set(kAlpha100ConfKey, BoolText(alpha->GetValue())); });
		update->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent &) { Set(kAutoUpdateConfKey, BoolText(update->GetValue())); });
		prefs->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { if (on_preferences) on_preferences(); });
		Bind(wxEVT_PAINT, [this](wxPaintEvent &) {
			wxAutoBufferedPaintDC dc(this);
			dc.SetBackground(wxBrush(Open() && !collapsed ? theme::Ui().surface2 : theme::Ui().surface));
			dc.Clear();
			dc.SetPen(wxPen(theme::Ui().border_solid, 1));
			dc.DrawLine(0, 0, GetClientSize().x, 0);
		});
		Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) { });
		ApplyTheme();
		Load();
		Apply();
	}

	bool Open() const { return OptBool(kSettingsOpenOpt, false); }

	void SetCollapsed(bool c) { collapsed = c; head->collapsed = c; Apply(); }

	/// Altura máxima do corpo (px): o resto do painel fica para a lista de ferramentas. Devolve true se mudou.
	bool SetMaxBodyHeight(int px) {
		px = std::max(px, FromDIP(90));
		if (body->max_height == px) return false;
		body->max_height = px;
		return true;
	}

	/// Relê o arquivo (outro programa, ou o loader, pode ter mexido).
	void Load() {
		std::string conf = ReadConf();
		(ConfLang(conf) == "pt" ? lang_pt : lang_en)->SetValue(true);
		alpha->SetValue(ConfBool(conf, kAlpha100ConfKey, false));
		update->SetValue(ConfBool(conf, kAutoUpdateConfKey, true));
	}

	void ApplyTheme() {
		auto const& pal = theme::Ui();
		body->SetBackgroundColour(pal.surface2);
		SetBackgroundColour(pal.surface);
		head->SetBackgroundColour(pal.surface);
		lang_label->SetBackgroundColour(pal.surface2);
		lang_label->SetForegroundColour(pal.text);
		scripts_title->SetBackgroundColour(pal.surface2);
		scripts_title->SetForegroundColour(pal.text2);
		divider->SetBackgroundColour(pal.border_solid);
		license->ApplyTheme();
		head->Refresh();
		body->Refresh();
		Refresh();
	}

	void Relayout() {
		body->InvalidateBestSize();
		body->Layout();
		body->FitInside();
		InvalidateBestSize();
		Layout();
		Refresh();
		if (on_relayout) on_relayout();
	}

	/// Abre o grupo e põe o foco no campo da chave.
	void FocusKey(wxString const& message) {
		if (!Open()) OPT_SET(kSettingsOpenOpt)->SetBool(true);
		license->ShowState(false, message);
		license->edit->SetFocus();
	}

	std::string State() const {
		return std::string("settings=") + (Open() ? "open" : "closed") + " lang=" + (lang_pt->GetValue() ? "pt" : "en") +
		       " alpha=" + BoolText(alpha->GetValue()) + " update=" + BoolText(update->GetValue()) +
		       " keyfocus=" + (license->edit->HasFocus() ? "1" : "0") +
		       " body=" + std::to_string(body->GetSize().y) + "/" + std::to_string(body->ContentHeight());
	}
	void TestLang(std::string const& v) { (v == "pt" ? lang_pt : lang_en)->SetValue(true); Set(kLangConfKey, v == "pt" ? "pt" : "en"); }
	void TestAlpha(bool v) { alpha->SetValue(v); Set(kAlpha100ConfKey, BoolText(v)); }
	void TestUpdate(bool v) { update->SetValue(v); Set(kAutoUpdateConfKey, BoolText(v)); }

private:
	class Head final : public wxWindow {
	public:
		std::function<void()> on_click;
		bool collapsed = false;

		explicit Head(wxWindow *parent) : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE) {
			SetBackgroundStyle(wxBG_STYLE_PAINT);
			SetMinSize(wxSize(-1, FromDIP(38)));
			Bind(wxEVT_PAINT, &Head::OnPaint, this);
			Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) { });
			Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &) { if (on_click) on_click(); });
			Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent &) { hover = true; SetCursor(wxCursor(wxCURSOR_HAND)); Refresh(); });
			Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &) { hover = false; SetCursor(wxNullCursor); Refresh(); });
			SetToolTip(_("Settings"));
		}
		bool AcceptsFocus() const override { return false; }
		bool open = false;

	private:
		bool hover = false;
		void OnPaint(wxPaintEvent &) {
			wxAutoBufferedPaintDC bdc(this);
			wxGCDC dc(bdc);
			auto const& pal = theme::Ui();
			wxColour bg = open ? pal.surface2 : pal.surface;
			dc.SetBackground(wxBrush(bg));
			dc.Clear();
			wxSize sz = GetClientSize();
			if (hover) {   // realce a 8 DIP das bordas, como na lista
				dc.SetPen(*wxTRANSPARENT_PEN);
				dc.SetBrush(wxBrush(skin::Blend(bg, pal.text, 0.08)));
				dc.DrawRoundedRectangle(FromDIP(8), FromDIP(4), sz.x - FromDIP(16), sz.y - FromDIP(8), FromDIP(6));
			}
			auto draw = [&](const char *id, int x) {
				wxBitmapBundle ic = icons::ById(id, 18, pal.text, pal.text2);
				if (!ic.IsOk()) return;
				wxBitmap bmp = ic.GetBitmapFor(this);
				if (bmp.IsOk()) dc.DrawBitmap(bmp, x, (sz.y - bmp.GetLogicalHeight()) / 2, true);
			};
			if (collapsed) {
				draw("settings", (sz.x - FromDIP(18)) / 2);
				return;
			}
			draw("settings", FromDIP(12));
			wxFont f = GetFont();
			f.SetWeight(wxFONTWEIGHT_SEMIBOLD);
			dc.SetFont(f);
			dc.SetTextForeground(pal.text);
			wxString label = _("Settings");
			wxSize ts = dc.GetTextExtent(label);
			dc.DrawText(label, FromDIP(12 + 18 + 8), (sz.y - ts.y) / 2);
			draw(open ? "chevron-up" : "chevron-down", sz.x - FromDIP(12 + 18));
		}
	};

	void Apply() {
		bool open = Open() && !collapsed;
		head->open = open;
		body->Show(open);
		if (open) license->ShowState(false);
		head->Refresh();
		Relayout();
	}

	/// Grava uma chave do tensho_global.conf (preservando as outras linhas) e recarrega os scripts.
	void Set(std::string_view key, const char *value) {
		if (!WriteConf(ConfSet(ReadConf(), key, value))) {
			license->ShowState(true, _("Could not write the license file."));
			return;
		}
		Diag(std::string("config ") + std::string(key) + "=" + value);
		if (on_changed) on_changed();
	}

	Head *head = nullptr;
	ScrollBody *body = nullptr;
	wxStaticText *lang_label = nullptr, *scripts_title = nullptr;
	wxRadioButton *lang_pt = nullptr, *lang_en = nullptr;
	wxWindow *lang_box = nullptr, *divider = nullptr;
	skin::Switch *alpha = nullptr, *update = nullptr;
	NavRow *prefs = nullptr;
	bool collapsed = false;
	agi::signal::Connection open_conn;
};

class Panel;
std::map<agi::Context *, Panel *> g_panels;

class Panel final : public wxPanel {
public:
	Panel(agi::Context *ctx, wxWindow *parent, wxSizer *root)
	: wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL | wxCLIP_CHILDREN)
	, ctx(ctx), root(root) {
		g_panels[ctx] = this;
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		header = new Header(this);
		list = new SideList(this);
		OPT_SET(kSettingsOpenOpt)->SetBool(false);   // as Configurações só abrem no clique, nunca junto com o painel
		settings = new SettingsBox(this);
		license = settings->license;
		list->focus_fallback = ctx->subsGrid;
		sizer = new wxBoxSizer(wxVERTICAL);
		sizer->Add(header, 0, wxEXPAND);
		sizer->Add(list, 1, wxEXPAND);
		sizer->Add(settings, 0, wxEXPAND);
		SetSizer(sizer);
		Bind(wxEVT_SIZE, [this](wxSizeEvent &e) { UpdateSettingsCap(); e.Skip(); });
		shadow_conn = OPT_SUB(kSettingsOpenOpt, [this](agi::OptionValue const&) { UpdateSettingsCap(); UpdateShadow(); });

		header->on_toggle = [this] { ToggleCollapsed(this->ctx); };
		list->on_activate = [this](int r) { Activate(r); };
		list->on_context = [this](int r, wxPoint p) { ContextMenu(r, p); };
		auto reload = [] {
			// o loader guarda a configuração na memória: recarregar os scripts o faz ler o arquivo de novo
			wxTheApp->CallAfter([] { if (config::global_scripts) config::global_scripts->Reload(); });
		};
		license->on_changed = [this, reload] { Rebuild(); reload(); };
		settings->on_changed = reload;
		settings->on_relayout = [this] { Layout(); Refresh(); };
		settings->on_expand_panel = [this] { OPT_SET(kCollapsedOpt)->SetBool(false); };
		settings->on_preferences = [this] {
			agi::Context *c = this->ctx;
			wxTheApp->CallAfter([c] { try { cmd::call("app/options", c); } catch (agi::Exception const&) { } });
		};

		fav_conn = OPT_SUB(kFavoritesOpt, [this](agi::OptionValue const&) { ScheduleRebuild(); });
		vis_conn = OPT_SUB(kVisibleOpt, [this](agi::OptionValue const&) { ApplyVisible(); });
		col_conn = OPT_SUB(kCollapsedOpt, [this](agi::OptionValue const&) { ApplyCollapsed(); });
		hotkey_conn = hotkey::inst->AddHotkeyChangeListener(&Panel::ScheduleRebuild, this);
		scripts_conn = config::global_scripts->AddScriptChangeListener(&Panel::ScheduleRebuild, this);
		local_conn = ctx->local_scripts->AddScriptChangeListener(&Panel::ScheduleRebuild, this);
		theme_listener = theme::AddListener([this] { OnTheme(); });
		if (ctx->parent) ctx->parent->Bind(wxEVT_ACTIVATE, &Panel::OnFrameActivate, this);
	}

	~Panel() override {
		theme::RemoveListener(theme_listener);
		g_panels.erase(ctx);
		if (ctx->parent) ctx->parent->Unbind(wxEVT_ACTIVATE, &Panel::OnFrameActivate, this);
	}

	/// Chamado uma vez, depois de o painel estar no cartão e no sizer.
	void Init(wxWindow *card_window) {
		card = card_window;
		OnTheme();
		ApplyCollapsed(false);
		ApplyVisible(false);
	}

	bool Visible() const { return OptBool(kVisibleOpt, true); }
	bool Collapsed() const { return OptBool(kCollapsedOpt, false); }

	std::vector<std::string> FavoriteIds() const { return layout.favorites; }

	// ---- ações ----
	void Run(std::string const& id) {
		if (!Exists(id)) { wxBell(); return; }
		wxWindow *focus = wxWindow::FindFocus();
		if (!focus || focus == this || IsDescendant(focus) || !ctx->parent || !ctx->parent->IsDescendant(focus)) focus = ctx->subsGrid;
		wxWeakRef<wxWindow> back(focus);
		agi::Context *c = ctx;
		Diag("executa " + id);
		wxTheApp->CallAfter([c, id, back] {
			// a macro roda dentro do cmd::call: as ferramentas do TenshoScripts leem a origem por tensho.ui.launched_from()
			luaui::SetLaunchedFromPanel(true);
			try { cmd::call(id, c); }
			catch (agi::Exception const&) { }
			luaui::SetLaunchedFromPanel(false);
			if (back && back->IsShownOnScreen()) back->SetFocus();
		});
	}

	void Activate(int r) {
		auto const& row = list->Rows()[r];
		if (row.locked) { ShowLicense(); return; }
		Run(row.id);
	}

	void ShowLicense() {
		if (Collapsed()) OPT_SET(kCollapsedOpt)->SetBool(false);
		settings->FocusKey(_("Enter your license key to unlock this tool."));
	}

	/// Troca a ordem na lista guardada (que pode ter ids sem comando): `id` passa para o lugar do vizinho visível.
	void MoveFav(std::string const& id, int delta) {
		auto stored = ReadList(kFavoritesOpt);
		auto const& shown = layout.favorites;
		auto it = std::find(shown.begin(), shown.end(), id);
		if (it == shown.end()) return;
		long i = it - shown.begin(), j = i + delta;
		if (j < 0 || j >= static_cast<long>(shown.size())) return;
		auto a = std::find(stored.begin(), stored.end(), shown[i]);
		auto b = std::find(stored.begin(), stored.end(), shown[j]);
		if (a == stored.end() || b == stored.end()) return;
		std::iter_swap(a, b);
		WriteList(kFavoritesOpt, std::move(stored));
	}

	void ToggleFavorite(std::string const& id) {
		auto stored = ReadList(kFavoritesOpt);
		auto it = std::find(stored.begin(), stored.end(), id);
		if (it != stored.end()) stored.erase(it);
		else stored.push_back(id);
		WriteList(kFavoritesOpt, std::move(stored));
	}

	void ContextMenu(int r, wxPoint) {
		Row const& row = list->Rows()[r];
		bool fav = std::find(layout.favorites.begin(), layout.favorites.end(), row.id) != layout.favorites.end();
		long idx = fav ? std::find(layout.favorites.begin(), layout.favorites.end(), row.id) - layout.favorites.begin() : -1;
		enum { ID_FAV = 1, ID_UP, ID_DOWN };
		wxMenu menu;
		menu.Append(ID_FAV, fav ? _("Remove from favorites") : _("Add to favorites"));
		if (fav) {
			menu.Append(ID_UP, _("Move up"))->Enable(idx > 0);
			menu.Append(ID_DOWN, _("Move down"))->Enable(idx + 1 < static_cast<long>(layout.favorites.size()));
		}
		std::string id = row.id;
		int choice = list->GetPopupMenuSelectionFromUser(menu);
		if (choice == ID_FAV) ToggleFavorite(id);
		else if (choice == ID_UP) MoveFav(id, -1);
		else if (choice == ID_DOWN) MoveFav(id, 1);
	}

	// ---- estado ----
	void ScheduleRebuild() {
		if (rebuild_pending) return;
		rebuild_pending = true;
		wxWeakRef<wxWindow> self(this);
		wxTheApp->CallAfter([this, self] {
			if (!self) return;
			rebuild_pending = false;
			Rebuild();
		});
	}

	void Rebuild() {
		auto stored = ReadList(kFavoritesOpt);
		layout = BuildLayout(stored, Exists, ToolIds());
		bool has_key = !SavedKey().empty();
		auto const& pal = theme::Ui();

		auto make = [&](std::string const& id, int fav_index) {
			Row r;
			try {
				cmd::Command *c = cmd::get(id);
				wxString disp = StripAmp(c->StrDisplay(ctx));
				if (disp.Trim().IsEmpty()) disp = StripAmp(c->StrMenu(ctx));
				if (!ToolMacro(id).empty()) {
					// o loader registra "TenshoScripts/<macro>" com a descricao ja traduzida (T(tool.key)): e ela que vira o nome
					wxString help = StripAmp(c->StrHelp()).Trim();
					disp.Replace("TenshoScripts/", "", false);
					if (!help.IsEmpty()) disp = help;
				}
				r.name = disp;
				if (const char *ic = IconOfId(id)) r.icon = icons::ById(ic, 18, pal.text, pal.text2);
				else if (!ToolMacro(id).empty()) r.icon = icons::ById(kGenericIcon, 18, pal.text, pal.text2);
				else {
					r.icon = icons::Bundle(id.c_str(), 18);
					if (!r.icon.IsOk()) { try { r.icon = c->Icon(18); } catch (...) { } }
					if (!r.icon.IsOk()) r.icon = icons::ById(kGenericIcon, 18, pal.text, pal.text2);
				}
			}
			catch (agi::Exception const&) { r.name = wxString::FromUTF8(id); }
			r.id = id;
			if (fav_index >= 0 && fav_index < 9) r.chip = ShortcutText("tensho/favorite/" + std::to_string(fav_index + 1));
			r.locked = IsPaidId(id) && !has_key;
			return r;
		};
		auto header_row = [](wxString const& t) { Row r; r.header = true; r.text = t; return r; };

		std::vector<Row> rows;
		if (!layout.favorites.empty()) {
			rows.push_back(header_row(_("Favorites")));
			for (size_t i = 0; i < layout.favorites.size(); ++i) rows.push_back(make(layout.favorites[i], static_cast<int>(i)));
		}
		if (!layout.tools.empty()) {
			rows.push_back(header_row(_("Tools")));
			for (auto const& id : layout.tools) rows.push_back(make(id, -1));
		}
		if (!layout.exclusive.empty()) {
			rows.push_back(header_row(_("Exclusive")));
			for (auto const& id : layout.exclusive) rows.push_back(make(id, -1));
		}
		list->SetRows(std::move(rows));
	}

	/// Altura máxima do corpo das Configurações: o resto fica para a lista de ferramentas (que não pode sumir)
	void UpdateSettingsCap() {
		int cap = GetClientSize().y - header->GetMinSize().y - FromDIP(38) - FromDIP(170);
		if (settings->SetMaxBodyHeight(cap)) settings->Relayout();
	}

	void UpdateShadow() {
		bool on = OptBool(kSettingsOpenOpt, false) && !Collapsed();
		if (list->end_shadow != on) { list->end_shadow = on; list->Refresh(); }
	}

	void ApplyVisible(bool relayout = true) {
		if (!card) return;
		bool v = Visible();
		root->Show(card, v, false);
		// 2.10: a margem direita da coluna principal só existe com o painel escondido; com ele visível, o espaço entre os
		// cartões é o do próprio cartão (o mesmo de vídeo/áudio/grade), sem a margem extra
		if (wxSizerItem *main_item = root->GetItem(static_cast<size_t>(0))) {
			int fl = main_item->GetFlag();
			main_item->SetFlag(v ? (fl & ~wxRIGHT) : (fl | wxRIGHT));
			main_item->SetBorder(OuterMargin());
		}
		if (relayout) RelayoutAbove(this);
		else GetParent()->GetParent()->Layout();
		if (v) Rebuild();
	}

	void ApplyCollapsed(bool relayout = true) {
		bool c = Collapsed();
		list->collapsed = c;
		header->collapsed = c;
		header->UpdateTip();
		settings->SetCollapsed(c);
		UpdateShadow();
		int extra = theme::Modern() ? 14 : 0;
		SetMinSize(wxSize(FromDIP((c ? kCollapsedWidth : kExpandedWidth) - extra), -1));
		Rebuild();
		header->Refresh();
		if (!c) license->ShowState(false);
		if (relayout) RelayoutAbove(this);
	}

	void OnTheme() {
		settings->ApplyTheme();
		SetBackgroundColour(theme::Ui().surface);
		int extra = theme::Modern() ? 14 : 0;
		SetMinSize(wxSize(FromDIP((Collapsed() ? kCollapsedWidth : kExpandedWidth) - extra), -1));
		Rebuild();
		Refresh();
		if (card) RelayoutAbove(this);
	}

	void OnFrameActivate(wxActivateEvent &e) {
		if (e.GetActive()) { ScheduleRebuild(); if (!Collapsed()) license->ShowState(false); }
		e.Skip();
	}

	// ---- teste de fumaça ----
	std::string Snapshot() const {
		std::string s = std::string("visible=") + (Visible() ? "1" : "0") + " shown=" + (IsShownOnScreen() ? "1" : "0") + " collapsed=" + (Collapsed() ? "1" : "0");
		wxRect r = card ? card->GetRect() : GetRect();
		s += " card=" + std::to_string(r.width) + "x" + std::to_string(r.height) + "@" + std::to_string(r.x) + "," + std::to_string(r.y);
		s += " panel=" + std::to_string(GetSize().x);
		if (card && card->GetParent()) {
			wxSize ms = card->GetParent()->GetSize(), cs = ctx->parent ? ctx->parent->GetClientSize() : wxSize();
			s += " mainpanel=" + std::to_string(ms.x) + "x" + std::to_string(ms.y) + " frame_client=" + std::to_string(cs.x) + "x" + std::to_string(cs.y);
		}
		wxColour sf = theme::Ui().surface;
		char col[40];
		snprintf(col, sizeof(col), " dark=%d surface=#%02x%02x%02x", theme::IsDark() ? 1 : 0, sf.Red(), sf.Green(), sf.Blue());
		s += col;
		std::string key = SavedKey();
		s += " " + settings->State();
		s += " chave=" + (key.empty() ? std::string("(nenhuma)") : MaskKey(key)) + " |";
		for (auto const& row : list->Rows()) {
			if (row.header) s += " [" + std::string(row.text.utf8_str()) + "]";
			else s += " " + std::string(row.name.utf8_str()) + (row.chip.empty() ? "" : "{" + row.chip + "}") + (row.locked ? "{lock}" : "");
		}
		return s;
	}

	/// Geometria dos cartões (teste de fumaça 2.10): retângulo de cada cartão na janela principal e a folga interna (px).
	std::string Geo() const {
		std::string s = "gap=" + std::to_string(FromDIP(3)) + " dip=" + std::to_string(FromDIP(100)) + " outer=" + std::to_string(OuterMargin());
		if (!card || !card->GetParent()) return s;
		wxSize cl = card->GetParent()->GetClientSize();
		s += " client=" + std::to_string(cl.x) + "x" + std::to_string(cl.y);
		for (wxWindow *w : card->GetParent()->GetChildren()) {
			if (w->GetName() != "tensho-card" || !w->IsShown()) continue;
			wxRect r = w->GetRect();
			std::string kind = w == card ? "painel" : (w->GetChildren().empty() ? "?" : std::string(w->GetChildren().front()->GetName().utf8_str()));
			s += " [" + kind + " " + std::to_string(r.x) + "," + std::to_string(r.y) + " " + std::to_string(r.width) + "x" + std::to_string(r.height) + "]";
		}
		return s;
	}

	Row const *FindRow(std::string const& what) const {
		for (auto const& row : list->Rows())
			if (!row.header && (row.id == what || std::string(row.name.utf8_str()) == what || ToolMacro(row.id) == what)) return &row;
		return nullptr;
	}

	void TestClick(std::string const& what) {
		if (auto const *r = FindRow(what)) Activate(static_cast<int>(r - list->Rows().data()));
		else Diag("click: nao achei " + what);
	}
	void TestMove(std::string const& what, int delta) {
		if (auto const *r = FindRow(what)) MoveFav(r->id, delta);
		else Diag("move: nao achei " + what);
	}
	void TestFav(std::string const& what) {
		if (auto const *r = FindRow(what)) ToggleFavorite(r->id);
		else Diag("fav: nao achei " + what);
	}
	void TestText(std::string const& t) { license->edit->SetValue(wxString::FromUTF8(t)); }
	void TestSave() { license->Save(); }
	void TestRemove() { license->Remove(); }
	SettingsBox *Settings() const { return settings; }

private:
	agi::Context *ctx;
	wxSizer *root;
	wxWindow *card = nullptr;
	wxBoxSizer *sizer = nullptr;
	Header *header = nullptr;
	SideList *list = nullptr;
	SettingsBox *settings = nullptr;
	LicenseBox *license = nullptr;
	Sections layout;
	bool rebuild_pending = false;
	int theme_listener = 0;
	agi::signal::Connection fav_conn, vis_conn, col_conn, hotkey_conn, scripts_conn, local_conn, shadow_conn;
};

Panel *PanelOf(agi::Context *c) {
	auto it = g_panels.find(c);
	return it == g_panels.end() ? nullptr : it->second;
}

}

void Create(agi::Context *context, wxWindow *parent, wxSizer *root) {
	auto *panel = new Panel(context, parent, root);
	wxWindow *card = Wrap(panel);
	// 2.10: mesma margem externa dos outros cartões em cima, embaixo e à direita (topo e base alinhados com vídeo e grade)
	root->Add(card, 0, wxEXPAND | wxTOP | wxBOTTOM | wxRIGHT, OuterMargin());
	panel->Init(card);
}

bool IsVisible(agi::Context *context) { return OptBool(kVisibleOpt, true) && PanelOf(context); }
bool IsCollapsed(agi::Context *) { return OptBool(kCollapsedOpt, false); }

void ToggleVisible(agi::Context *) {
	OPT_SET(kSettingsOpenOpt)->SetBool(false);   // o painel volta mostrando as ferramentas, não as Configurações
	OPT_SET(kVisibleOpt)->SetBool(!OptBool(kVisibleOpt, true));
}
void ToggleCollapsed(agi::Context *) {
	OPT_SET(kSettingsOpenOpt)->SetBool(false);
	// recolher com o painel escondido o mostra
	if (!OptBool(kVisibleOpt, true)) OPT_SET(kVisibleOpt)->SetBool(true);
	OPT_SET(kCollapsedOpt)->SetBool(!OptBool(kCollapsedOpt, false));
}

void RunFavorite(agi::Context *context, int n) {
	Panel *p = PanelOf(context);
	if (!p) { wxBell(); return; }
	auto favs = p->FavoriteIds();
	if (n < 1 || n > static_cast<int>(favs.size()) || !Exists(favs[n - 1])) { wxBell(); return; }
	p->Run(favs[n - 1]);
}

bool TestCommand(agi::Context *context, std::string const& line) {
	if (line.rfind("sb ", 0) != 0) return false;
	Panel *p = PanelOf(context);
	std::string rest = line.substr(3);
	if (!p) { Diag("sem painel"); return true; }
	auto starts = [&](const char *s) { return rest.rfind(s, 0) == 0; };
	if (rest == "snap") Diag("SNAP " + p->Snapshot());
	else if (rest == "geo") Diag("GEO " + p->Geo());
	else if (starts("click ")) p->TestClick(rest.substr(6));
	else if (starts("fav ")) p->TestFav(rest.substr(4));
	else if (starts("move ")) {
		std::string t = rest.substr(5);
		int delta = 0;
		if (t.size() > 3 && t.compare(t.size() - 3, 3, " up") == 0) { delta = -1; t.resize(t.size() - 3); }
		else if (t.size() > 5 && t.compare(t.size() - 5, 5, " down") == 0) { delta = 1; t.resize(t.size() - 5); }
		p->TestMove(t, delta);
	}
	else if (starts("text ")) p->TestText(rest.substr(5));
	else if (rest == "save") p->TestSave();
	else if (rest == "remove") p->TestRemove();
	else if (rest == "settings") OPT_SET(kSettingsOpenOpt)->SetBool(!OptBool(kSettingsOpenOpt, false));
	else if (starts("lang ")) p->Settings()->TestLang(rest.substr(5));
	else if (starts("alpha ")) p->Settings()->TestAlpha(rest.substr(6) == "true");
	else if (starts("update ")) p->Settings()->TestUpdate(rest.substr(7) == "true");
	else if (rest == "collapse") ToggleCollapsed(context);
	else if (rest == "toggle") ToggleVisible(context);
	else if (starts("fkey ")) RunFavorite(context, atoi(rest.c_str() + 5));
	else if (starts("hk ")) {
		// tecla simulada pelo mesmo caminho do teclado real (hotkey::check no contexto da grade): "hk Alt-1"
		std::string combo = rest.substr(3);
		wxKeyEvent ev(wxEVT_KEY_DOWN);
		ev.m_keyCode = static_cast<unsigned char>(combo.back());
		ev.m_altDown = combo.find("Alt-") != std::string::npos;
		ev.m_controlDown = combo.find("Ctrl-") != std::string::npos;
		ev.m_shiftDown = combo.find("Shift-") != std::string::npos;
		bool handled = hotkey::check("Subtitle Grid", context, ev);
		Diag(std::string("hk ") + combo + " tratado=" + (handled ? "1" : "0"));
	}
	return true;
}

}
