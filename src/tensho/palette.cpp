// Tensho Edition: paleta de comandos (ver palette.h).

#include "palette.h"
#include "palette_match.h"
#include "theme.h"

#include "command/command.h"
#include "include/aegisub/context.h"
#include "include/aegisub/hotkey.h"
#include "options.h"

#include <libaegisub/exception.h>
#include <libaegisub/option.h>

#include <wx/app.h>
#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/display.h>
#include <wx/frame.h>
#include <wx/graphics.h>
#include <wx/bmpbndl.h>
#include <wx/utils.h>
#include <wx/intl.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/textctrl.h>
#include <wx/translation.h>
#include <wx/vscroll.h>
#include <wx/weakref.h>

#include <algorithm>
#include <tuple>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>

namespace tensho::palette {

namespace {

constexpr const char *kFavoritesOpt = "Tensho/Favorites";
constexpr const char *kRecentOpt = "Tensho/Palette/Recent";
constexpr size_t kMaxRecent = 20;
constexpr size_t kShownRecent = 8;

struct Item {
	std::string id;
	std::string name_utf8;
	wxString name;
	wxString category;
	std::vector<std::string> keys;   ///< teclas do atalho, uma por chip
	bool available = true;
	int toggle = -1;                 ///< -1 não é de alternar; 0 desligado; 1 ligado
	cmd::Command *command = nullptr;
	wxBitmapBundle icon;
	bool icon_loaded = false;
};

struct Row {
	bool header = false;
	wxString text;
	int item = -1;
	std::vector<int> pos;   ///< letras casadas no nome
};

// ---- opções (listas de nomes) ----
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
	out << "[palette] " << text << "\n";
}

wxString StripAmp(wxString s) {
	s.Replace("&&", "\x01");
	s.Replace("&", "");
	s.Replace("\x01", "&");
	return s;
}

/// Comandos que não fazem sentido numa lista de busca: grupos de menu sem ação, a própria paleta.
bool Hidden(std::string_view id) {
	return id.rfind("recent/", 0) == 0 || id == "tensho/palette";
}

wxString CategoryOf(std::string const& id, wxString const& display) {
	if (id.rfind("tensho/", 0) == 0) return _("Tensho");
	if (id.rfind("automation/", 0) == 0)
		return display.StartsWith("Tensho") ? _("Tensho") : _("Automation");
	auto slash = id.find('/');
	std::string prefix = id.substr(0, slash);
	if (prefix == "video") return _("Video");
	if (prefix == "audio") return _("Audio");
	if (prefix == "edit") return _("Editing");
	if (prefix == "subtitle") return _("Subtitle");
	if (prefix == "grid") return _("Grid");
	if (prefix == "time") return _("Timing");
	if (prefix == "tool") return _("Tools");
	if (prefix == "app") return _("Application");
	if (prefix == "help") return _("Help");
	if (prefix == "keyframe") return _("Keyframes");
	if (prefix == "timecode") return _("Timecodes");
	if (prefix == "am") return _("Automation");
	return wxString::FromUTF8(prefix);
}

std::vector<std::string> SplitKeys(std::string const& s) {
	std::vector<std::string> out;
	std::string cur;
	for (size_t i = 0; i < s.size(); ++i) {
		if (s[i] == '-' && !cur.empty() && i + 1 < s.size()) { out.push_back(cur); cur.clear(); }
		else cur += s[i];
	}
	if (!cur.empty()) out.push_back(cur);
	return out;
}

std::vector<std::string> ShortcutOf(agi::Context *ctx, std::string const& id) {
	for (const char *c : {"Default", "Subtitle Grid", "Video", "Audio", "Subtitle Edit Box", "Always"}) {
		try {
			std::string_view s = hotkey::get_hotkey_str_first(c, id);
			if (!s.empty()) return SplitKeys(std::string(s));
		}
		catch (...) { }
	}
	(void)ctx;
	return {};
}

wxColour WithAlpha(wxColour c, unsigned char a) { return wxColour(c.Red(), c.Green(), c.Blue(), a); }

// ---- lista desenhada por nós ----
class ResultList final : public wxVScrolledWindow {
public:
	std::function<void(int row, bool star)> on_click;
	wxWindow *focus_target = nullptr;   ///< a caixa de busca: o foco volta para ela

	ResultList(wxWindow *parent, std::vector<Item> &items) : wxVScrolledWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxWANTS_CHARS), items(items) {
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		Bind(wxEVT_PAINT, &ResultList::OnPaint, this);
		Bind(wxEVT_LEFT_DOWN, &ResultList::OnLeftDown, this);
		Bind(wxEVT_ERASE_BACKGROUND, [](wxEraseEvent &) { });
		// o foco fica sempre na caixa de busca
		Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent &e) { if (focus_target) focus_target->SetFocus(); e.Skip(false); });
	}

	void SetRows(std::vector<Row> r) {
		rows = std::move(r);
		SetRowCount(rows.size());
		RefreshAll();
	}
	std::vector<Row> const& Rows() const { return rows; }
	int Selected() const { return sel; }
	void Select(int row) {
		sel = row;
		if (row >= 0) {
			// mostra o cabeçalho junto se for o primeiro item do grupo
			size_t target = row;
			if (row > 0 && rows[row - 1].header) target = row - 1;
			EnsureVisibleRow(target);
			EnsureVisibleRow(row);
		}
		Refresh();
	}

	/// Rola o mínimo para a linha ficar inteira na tela.
	void EnsureVisibleRow(size_t row) {
		if (row >= rows.size()) return;
		size_t first = GetVisibleRowsBegin();
		if (row < first) { ScrollToRow(row); return; }
		int avail = GetClientSize().y, y = 0;
		for (size_t r = first; r <= row; ++r) y += OnGetRowHeight(r);
		if (y <= avail) return;
		int total = OnGetRowHeight(row);
		size_t top = row;
		while (top > 0 && total + OnGetRowHeight(top - 1) <= avail) { --top; total += OnGetRowHeight(top); }
		ScrollToRow(top);
	}

protected:
	wxCoord OnGetRowHeight(size_t row) const override {
		return row < rows.size() && rows[row].header ? FromDIP(28) : FromDIP(38);
	}

private:
	std::vector<Item> &items;
	std::vector<Row> rows;
	int sel = -1;

	int RowAt(int y) const {
		int top = 0;
		for (size_t r = GetVisibleRowsBegin(); r < GetVisibleRowsEnd() && r < rows.size(); ++r) {
			int h = OnGetRowHeight(r);
			if (y >= top && y < top + h) return static_cast<int>(r);
			top += h;
		}
		return -1;
	}

	void OnLeftDown(wxMouseEvent &e) {
		int r = RowAt(e.GetY());
		if (r < 0 || rows[r].header) return;
		bool star = e.GetX() >= GetClientSize().x - FromDIP(36);
		if (on_click) on_click(r, star);
	}

	static void DrawStar(wxGraphicsContext *gc, double cx, double cy, double r, bool filled, wxColour col) {
		wxGraphicsPath path = gc->CreatePath();
		for (int i = 0; i < 10; ++i) {
			double rad = (i % 2 == 0) ? r : r * 0.45;
			double a = -M_PI / 2 + i * M_PI / 5;
			double x = cx + rad * std::cos(a), y = cy + rad * std::sin(a);
			if (i == 0) path.MoveToPoint(x, y); else path.AddLineToPoint(x, y);
		}
		path.CloseSubpath();
		gc->SetPen(wxPen(col, 1.4));
		gc->SetBrush(filled ? wxBrush(col) : *wxTRANSPARENT_BRUSH);
		gc->DrawPath(path);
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

	void DrawRow(wxGCDC &dc, size_t r, int top, int h, int width) {
		auto const& pal = theme::Ui();
		Row const& row = rows[r];
		wxFont base = GetFont();
		if (row.header) {
			wxFont f = base;
			f.SetPointSize(std::max(7, base.GetPointSize() - 1));
			f.SetWeight(wxFONTWEIGHT_SEMIBOLD);
			dc.SetFont(f);
			dc.SetTextForeground(pal.text2);
			wxSize ts = dc.GetTextExtent(row.text);
			dc.DrawText(row.text, FromDIP(18), top + h - ts.y - FromDIP(3));
			return;
		}
		Item &it = items[row.item];
		bool selected = static_cast<int>(r) == sel;
		int cy = top + h / 2;
		if (selected) {
			dc.SetPen(*wxTRANSPARENT_PEN);
			dc.SetBrush(wxBrush(WithAlpha(pal.accent, 64)));
			dc.DrawRoundedRectangle(FromDIP(6), top + FromDIP(2), width - FromDIP(12), h - FromDIP(4), FromDIP(6));
			dc.SetBrush(wxBrush(pal.accent));
			dc.DrawRoundedRectangle(FromDIP(6), top + FromDIP(8), FromDIP(3), h - FromDIP(16), FromDIP(1));
		}

		// ícone
		int isz = FromDIP(18);
		if (!it.icon_loaded) {
			it.icon_loaded = true;
			try {
				it.icon = icons::Bundle(it.id.c_str(), 18);
				if (!it.icon.IsOk() && it.command) it.icon = it.command->Icon(18);
			}
			catch (...) { it.icon = wxBitmapBundle(); }
		}
		if (it.icon.IsOk()) {
			wxBitmap bmp = it.icon.GetBitmapFor(this);
			if (bmp.IsOk()) dc.DrawBitmap(bmp, FromDIP(18), cy - bmp.GetLogicalHeight() / 2, true);
		}
		(void)isz;

		// da direita para a esquerda: estrela, chips, categoria (ou aviso)
		int right = width - FromDIP(14);
		bool fav = favorites && favorites->count(it.id);
		if (fav || selected) DrawStar(dc.GetGraphicsContext(), right - FromDIP(9), cy, FromDIP(7), fav, fav ? wxColour(245, 165, 36) : pal.text2);
		right -= FromDIP(30);

		wxFont smallf = base;
		smallf.SetPointSize(std::max(7, base.GetPointSize() - 1));
		for (size_t k = it.keys.size(); k-- > 0;) {
			int cw = 0;
			DrawChip(dc, wxString::FromUTF8(it.keys[k]), right, cy, smallf, &cw);
			right -= cw + FromDIP(4);
		}
		right -= FromDIP(6);
		wxString side = it.available ? it.category : _("unavailable right now");
		if (!side.empty()) {
			dc.SetFont(smallf);
			dc.SetTextForeground(pal.text2);
			wxSize ss = dc.GetTextExtent(side);
			dc.DrawText(side, right - ss.x, cy - ss.y / 2);
			right -= ss.x + FromDIP(12);
		}

		// nome, cortado no espaço que sobra
		int left = FromDIP(46);
		dc.SetClippingRegion(wxRect(left, top, std::max(0, right - left), h));
		int x = left;
		wxColour fg = it.available ? pal.text : pal.text2;
		for (auto const& seg : palette::Segments(it.name_utf8, row.pos)) {
			wxFont f = base;
			if (seg.second) f.SetWeight(wxFONTWEIGHT_BOLD);
			dc.SetFont(f);
			dc.SetTextForeground(seg.second ? pal.accent : fg);
			wxString t = wxString::FromUTF8(seg.first);
			wxSize ts = dc.GetTextExtent(t);
			dc.DrawText(t, x, cy - ts.y / 2);
			x += ts.x;
		}
		dc.DestroyClippingRegion();
		if (it.toggle >= 0 && x + FromDIP(16) < right) {
			int rad = FromDIP(4);
			dc.SetPen(wxPen(it.toggle ? pal.accent : pal.text2, 1));
			dc.SetBrush(it.toggle ? wxBrush(pal.accent) : *wxTRANSPARENT_BRUSH);
			dc.DrawCircle(x + FromDIP(12), cy, rad);
		}
	}

	void OnPaint(wxPaintEvent &) {
		wxAutoBufferedPaintDC bdc(this);
		wxGCDC dc(bdc);
		auto const& pal = theme::Ui();
		dc.SetBackground(wxBrush(pal.surface2));
		dc.Clear();
		wxSize sz = GetClientSize();
		int y = 0;
		for (size_t r = GetVisibleRowsBegin(); r < GetVisibleRowsEnd() && r < rows.size(); ++r) {
			int h = OnGetRowHeight(r);
			DrawRow(dc, r, y, h, sz.x);
			y += h;
		}
		if (rows.empty()) {
			dc.SetFont(GetFont());
			dc.SetTextForeground(pal.text2);
			wxString t = _("No commands found");
			wxSize ts = dc.GetTextExtent(t);
			dc.DrawText(t, (sz.x - ts.x) / 2, FromDIP(24));
		}
	}

public:
	std::set<std::string> *favorites = nullptr;
};

// ---- cabeçalho: lupa e caixa de busca ----
class SearchHeader final : public wxPanel {
public:
	wxTextCtrl *edit;

	explicit SearchHeader(wxWindow *parent) : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL) {
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		auto const& pal = theme::Ui();
		edit = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxTE_PROCESS_ENTER);
		wxFont f = GetFont();
		f.SetPointSize(f.GetPointSize() + 2);
		edit->SetFont(f);
		edit->SetBackgroundColour(pal.surface2);
		edit->SetForegroundColour(pal.text);
		edit->SetHint(_("Search command..."));
		Bind(wxEVT_PAINT, &SearchHeader::OnPaint, this);
		Bind(wxEVT_SIZE, [this](wxSizeEvent &e) { Place(); e.Skip(); });
	}

	wxSize DoGetBestSize() const override { return wxSize(-1, FromDIP(52)); }

private:
	void Place() {
		wxSize sz = GetClientSize();
		int h = edit->GetBestSize().y;
		int x = FromDIP(48);
		edit->SetSize(x, (sz.y - h) / 2, std::max(10, sz.x - x - FromDIP(18)), h);
	}

	void OnPaint(wxPaintEvent &) {
		wxAutoBufferedPaintDC bdc(this);
		wxGCDC dc(bdc);
		auto const& pal = theme::Ui();
		dc.SetBackground(wxBrush(pal.surface2));
		dc.Clear();
		wxSize sz = GetClientSize();
		// lupa
		wxGraphicsContext *gc = dc.GetGraphicsContext();
		double cx = FromDIP(26), cy = sz.y / 2.0 - FromDIP(1), r = FromDIP(6);
		gc->SetPen(wxPen(pal.text2, FromDIP(2)));
		gc->SetBrush(*wxTRANSPARENT_BRUSH);
		gc->DrawEllipse(cx - r, cy - r, 2 * r, 2 * r);
		wxGraphicsPath p = gc->CreatePath();
		p.MoveToPoint(cx + r * 0.72, cy + r * 0.72);
		p.AddLineToPoint(cx + r * 1.6, cy + r * 1.6);
		gc->StrokePath(p);
		// separador
		dc.SetPen(wxPen(pal.border_solid, 1));
		dc.DrawLine(0, sz.y - 1, sz.x, sz.y - 1);
	}
};

class PaletteFrame;
PaletteFrame *g_frame = nullptr;

class PaletteFrame final : public wxFrame {
public:
	PaletteFrame(agi::Context *ctx, wxWindow *prev_focus)
	: wxFrame(ctx->parent, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxFRAME_NO_TASKBAR | wxFRAME_FLOAT_ON_PARENT | wxBORDER_NONE | wxCLIP_CHILDREN)
	, ctx(ctx), prev_focus(prev_focus) {
		g_frame = this;   // antes do Show(): a ativação já pode chamar Dismiss
		auto const& pal = theme::Ui();
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		SetBackgroundColour(pal.surface2);

		wxSize size(FromDIP(560), FromDIP(420));
		wxRect pr = ctx->parent->GetScreenRect();
		wxPoint pos(pr.x + (pr.width - size.x) / 2, pr.y + pr.height * 15 / 100);
		int d = wxDisplay::GetFromWindow(ctx->parent);
		if (d != wxNOT_FOUND) {
			wxRect area = wxDisplay(static_cast<unsigned>(d)).GetClientArea();
			pos.x = std::clamp(pos.x, area.x, std::max(area.x, area.GetRight() - size.x));
			pos.y = std::clamp(pos.y, area.y, std::max(area.y, area.GetBottom() - size.y));
		}
		SetSize(pos.x, pos.y, size.x, size.y);

		header = new SearchHeader(this);
		list = new ResultList(this, items);
		list->favorites = &favorites;
		list->focus_target = header->edit;
		auto *sizer = new wxBoxSizer(wxVERTICAL);
		sizer->Add(header, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 1);
		sizer->Add(list, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 1);
		SetSizer(sizer);
		Layout();

		BuildItems();
		for (auto const& s : ReadList(kFavoritesOpt)) { fav_order.push_back(s); favorites.insert(s); }
		recent = ReadList(kRecentOpt);
		Refilter();

		header->edit->Bind(wxEVT_TEXT, [this](wxCommandEvent &) { Refilter(); });
		Bind(wxEVT_CHAR_HOOK, &PaletteFrame::OnCharHook, this);
		Bind(wxEVT_ACTIVATE, &PaletteFrame::OnActivate, this);
		Bind(wxEVT_PAINT, &PaletteFrame::OnPaint, this);
		Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent &) { Dismiss(true); });
		list->on_click = [this](int row, bool star) {
			int idx = list->Rows()[row].item;
			if (star) { list->Select(row); ToggleFavorite(); }
			else Execute(idx);
		};

		Decorate();
		Show();
		header->edit->SetFocus();
	}

	~PaletteFrame() override { if (g_frame == this) g_frame = nullptr; }

	/// Fecha. `restore_focus`: devolve o foco ao controle de onde a paleta foi aberta.
	void Dismiss(bool restore_focus) {
		if (closing) return;
		closing = true;
		if (g_frame == this) g_frame = nullptr;
		Hide();
		if (restore_focus && prev_focus) prev_focus->SetFocus();
		Destroy();
	}

	// ---- para os testes de fumaça ----
	void TestType(std::string const& text) { header->edit->SetValue(wxString::FromUTF8(text)); }
	void TestKey(std::string const& k) {
		if (k == "up") Move(-1);
		else if (k == "down") Move(1);
		else if (k == "pgup") Move(-8);
		else if (k == "pgdn") Move(8);
		else if (k == "enter") ExecuteSelected();
		else if (k == "esc") Dismiss(true);
		else if (k == "fav") ToggleFavorite();
	}
	std::string Snapshot() const {
		std::string s = "query='" + std::string(header->edit->GetValue().utf8_str()) + "' linhas=" + std::to_string(list->Rows().size()) + " sel=" + std::to_string(list->Selected()) + " |";
		size_t n = 0;
		for (auto const& r : list->Rows()) {
			if (++n > 14) { s += " ..."; break; }
			s += r.header ? " [" + std::string(r.text.utf8_str()) + "]" : " " + items[r.item].id + (items[r.item].available ? "" : "(indisp)") + (favorites.count(items[r.item].id) ? "*" : "");
		}
		return s;
	}

private:
	agi::Context *ctx;
	wxWeakRef<wxWindow> prev_focus;
	SearchHeader *header = nullptr;
	ResultList *list = nullptr;
	std::vector<Item> items;
	std::vector<Candidate> cands;
	std::vector<int> cand_item;   ///< candidato -> índice em items
	std::vector<std::string> fav_order;
	std::set<std::string> favorites;
	std::vector<std::string> recent;
	bool activated = false;
	bool closing = false;

	void BuildItems() {
		for (std::string_view name : cmd::get_registered_commands()) {
			if (Hidden(name)) continue;
			try {
				cmd::Command *c = cmd::get(name);
				wxString disp = StripAmp(c->StrDisplay(ctx));
				if (disp.IsEmpty()) disp = StripAmp(c->StrMenu(ctx));
				if (disp.Trim().IsEmpty()) continue;
				Item it;
				it.id = std::string(name);
				it.name = disp;
				it.name_utf8 = disp.utf8_str().data();
				it.category = CategoryOf(it.id, disp);
				it.keys = ShortcutOf(ctx, it.id);
				it.command = c;
				try { it.available = c->Validate(ctx); } catch (...) { it.available = false; }
				if (c->Type() & cmd::COMMAND_TOGGLE) {
					try { it.toggle = c->IsActive(ctx) ? 1 : 0; } catch (...) { it.toggle = 0; }
				}
				wxString en = wxTranslations::GetUntranslatedString(disp);
				Candidate cd;
				cd.name = it.name_utf8;
				cd.name_en = en.utf8_str().data();
				cd.id = it.id;
				cd.help = StripAmp(c->StrHelp()).utf8_str().data();
				cd.boost = (it.id.rfind("tensho/", 0) == 0 || disp.StartsWith("Tensho")) ? 15 : 0;
				items.push_back(std::move(it));
				cands.push_back(std::move(cd));
				cand_item.push_back(static_cast<int>(items.size()) - 1);
			}
			catch (...) { }
		}
	}

	int FindItem(std::string const& id) const {
		for (size_t i = 0; i < items.size(); ++i) if (items[i].id == id) return static_cast<int>(i);
		return -1;
	}

	void Refilter() {
		std::string q = header->edit->GetValue().utf8_str().data();
		std::string keep;
		if (list->Selected() >= 0 && list->Selected() < static_cast<int>(list->Rows().size()) && !list->Rows()[list->Selected()].header)
			keep = items[list->Rows()[list->Selected()].item].id;
		std::vector<Row> rows;
		auto ranked = palette::Rank(cands, q);
		bool empty_query = true;
		for (char c : q) if (c != ' ') empty_query = false;
		if (!empty_query) {
			for (auto const& r : ranked) {
				if (rows.size() >= 300) break;
				Row row;
				row.item = cand_item[r.index];
				row.pos = r.name_pos;
				rows.push_back(std::move(row));
			}
			// comandos indisponiveis agora vao para o fim, mantendo a ordem da pontuacao
			std::stable_partition(rows.begin(), rows.end(), [&](Row const& r) { return items[r.item].available; });
			keep.clear();
		}
		else {
			std::set<int> used;
			auto add_group = [&](wxString const& title, std::vector<int> const& group) {
				if (group.empty()) return;
				Row h; h.header = true; h.text = title;
				rows.push_back(h);
				for (int i : group) { Row r; r.item = i; rows.push_back(r); used.insert(i); }
			};
			std::vector<int> favs, recs;
			for (auto const& id : fav_order) { int i = FindItem(id); if (i >= 0 && !used.count(i) && std::find(favs.begin(), favs.end(), i) == favs.end()) favs.push_back(i); }
			add_group(_("Favorites"), favs);
			for (auto const& id : recent) {
				if (recs.size() >= kShownRecent) break;
				int i = FindItem(id);
				if (i >= 0 && !used.count(i) && std::find(recs.begin(), recs.end(), i) == recs.end()) recs.push_back(i);
			}
			add_group(_("Recent commands"), recs);
			if (!rows.empty()) { Row h; h.header = true; h.text = _("All commands"); rows.push_back(h); }
			// disponiveis primeiro, cada grupo em ordem alfabetica
			std::vector<std::tuple<bool, std::u32string, int>> rest;
			for (size_t i = 0; i < items.size(); ++i)
				if (!used.count(static_cast<int>(i))) rest.emplace_back(!items[i].available, palette::Fold(items[i].name_utf8), static_cast<int>(i));
			std::sort(rest.begin(), rest.end());
			for (auto const& p : rest) { Row r; r.item = std::get<2>(p); rows.push_back(r); }
		}
		int select = -1;
		for (size_t i = 0; i < rows.size(); ++i) {
			if (rows[i].header) continue;
			if (select < 0) select = static_cast<int>(i);
			if (!keep.empty() && items[rows[i].item].id == keep) { select = static_cast<int>(i); break; }
		}
		list->SetRows(std::move(rows));
		if (select == 0 || select < 0) list->ScrollToRow(0);
		list->Select(select);
	}

	void Move(int delta) {
		auto const& rows = list->Rows();
		if (rows.empty()) return;
		int cur = list->Selected();
		int step = delta < 0 ? -1 : 1;
		int remaining = std::abs(delta);
		int next = cur;
		while (remaining > 0) {
			int probe = next + step;
			while (probe >= 0 && probe < static_cast<int>(rows.size()) && rows[probe].header) probe += step;
			if (probe < 0 || probe >= static_cast<int>(rows.size())) break;
			next = probe;
			--remaining;
		}
		if (next != cur) list->Select(next);
	}

	void ToggleFavorite() {
		int sel = list->Selected();
		if (sel < 0 || list->Rows()[sel].header) return;
		std::string id = items[list->Rows()[sel].item].id;
		if (favorites.count(id)) {
			favorites.erase(id);
			fav_order.erase(std::remove(fav_order.begin(), fav_order.end(), id), fav_order.end());
		}
		else {
			favorites.insert(id);
			fav_order.push_back(id);
		}
		WriteList(kFavoritesOpt, fav_order);
		// com a busca vazia o favorito sobe; o foco da seleção acompanha o comando
		Refilter();
		for (size_t i = 0; i < list->Rows().size(); ++i)
			if (!list->Rows()[i].header && items[list->Rows()[i].item].id == id) { list->Select(static_cast<int>(i)); break; }
	}

	void ExecuteSelected() {
		int sel = list->Selected();
		if (sel < 0 || list->Rows()[sel].header) return;
		Execute(list->Rows()[sel].item);
	}

	void Execute(int idx) {
		Item const& it = items[idx];
		if (!it.available) { wxBell(); return; }
		std::string id = it.id;
		recent.erase(std::remove(recent.begin(), recent.end(), id), recent.end());
		recent.insert(recent.begin(), id);
		if (recent.size() > kMaxRecent) recent.resize(kMaxRecent);
		WriteList(kRecentOpt, recent);

		agi::Context *c = ctx;
		Dismiss(true);
		wxTheApp->CallAfter([c, id] {
			try { cmd::call(id, c); }
			catch (agi::Exception const&) { }
		});
	}

	void OnCharHook(wxKeyEvent &e) {
		int k = e.GetKeyCode();
		switch (k) {
		case WXK_ESCAPE: Dismiss(true); return;
		case WXK_UP: case WXK_NUMPAD_UP: Move(-1); return;
		case WXK_DOWN: case WXK_NUMPAD_DOWN: Move(1); return;
		case WXK_PAGEUP: case WXK_NUMPAD_PAGEUP: Move(-8); return;
		case WXK_PAGEDOWN: case WXK_NUMPAD_PAGEDOWN: Move(8); return;
		case WXK_RETURN: case WXK_NUMPAD_ENTER: ExecuteSelected(); return;
		default: break;
		}
		if ((k == 'D' || k == 'd') && e.ControlDown() && !e.AltDown() && !e.ShiftDown()) { ToggleFavorite(); return; }
		e.Skip();
	}

	void OnActivate(wxActivateEvent &e) {
		if (e.GetActive()) activated = true;
		else if (activated && !closing) { Diag("fechada: perdeu a ativacao"); Dismiss(false); }   // clique fora
		e.Skip();
	}

	void OnPaint(wxPaintEvent &) {
		wxAutoBufferedPaintDC bdc(this);
		wxGCDC dc(bdc);
		auto const& pal = theme::Ui();
		dc.SetBackground(wxBrush(pal.surface2));
		dc.Clear();
		wxSize sz = GetClientSize();
		dc.SetPen(wxPen(pal.border_solid, 1));
		dc.SetBrush(*wxTRANSPARENT_BRUSH);
		dc.DrawRoundedRectangle(0, 0, sz.x, sz.y, FromDIP(10));
	}

	/// Cantos arredondados e sombra do Windows 11 (sem efeito, e sem erro, nas versões antigas).
	void Decorate() {
		HWND h = GetHWND();
		if (!h) return;
		DWORD round = 2;   // DWMWCP_ROUND
		DwmSetWindowAttribute(h, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &round, sizeof(round));
		MARGINS m = {0, 0, 0, 1};
		DwmExtendFrameIntoClientArea(h, &m);
	}
};

}

void Toggle(agi::Context *context) {
	if (g_frame) { g_frame->Dismiss(true); return; }
	if (!context || !context->parent) return;
	wxWindow *focus = wxWindow::FindFocus();
	Diag(std::string("abrindo; foco anterior: ") + (focus ? std::string(wxString(focus->GetClassInfo()->GetClassName()).utf8_str()) : "(nenhum)"));
	new PaletteFrame(context, focus);
}

bool TestCommand(agi::Context *context, std::string const& line) {
	auto starts = [&](const char *p) { return line.rfind(p, 0) == 0; };
	if (line == "palette") { Toggle(context); Diag("aberta"); return true; }
	if (starts("ptype ")) { if (g_frame) g_frame->TestType(line.substr(6)); return true; }
	if (line == "pclear") { if (g_frame) g_frame->TestType(""); return true; }
	if (starts("pkey ")) { if (g_frame) g_frame->TestKey(line.substr(5)); return true; }
	if (line == "psnap") { Diag("SNAP " + (g_frame ? g_frame->Snapshot() : std::string("(fechada)"))); return true; }
	return false;
}

}
