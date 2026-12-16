// Copyright (c) 2005, Rodrigo Braz Monteiro
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

/// @file toggle_bitmap.cpp
/// @brief Toggle-button rendered as a bitmap on a coloured background
/// @ingroup custom_control
///

#include "toggle_bitmap.h"

#include "command/command.h"
#include "options.h"
#include "tensho/modern.h" // Tensho Edition

#ifdef _WIN32
#include "tensho/icons.h" // Tensho Edition
#include "tensho/skin.h" // Tensho Edition
#include "tensho/theme.h" // Tensho Edition
#endif
#include <wx/dcgraph.h>
#include <wx/dcbuffer.h>
#include <wx/settings.h>
#include <wx/tglbtn.h>

ToggleBitmap::ToggleBitmap(wxWindow *parent, agi::Context *context, const char *cmd_name, int icon_size, const char *ht_ctx, wxSize const& size)
: wxControl(parent, -1, wxDefaultPosition, wxDefaultSize, (tensho::Modern() ? wxBORDER_NONE : OPT_GET("App/Dark Mode")->GetBool() ? wxBORDER_SIMPLE : wxSUNKEN_BORDER))
, context(context)
, command(*cmd::get(cmd_name))
, imgs(command.Icon(icon_size))
, tool_tip_binding(this, command.StrHelp(), ht_ctx, cmd_name)
{
	wxBitmap img = imgs.GetBitmapFor(this);
	int w = size.GetWidth() != -1 ? size.GetWidth() : img.GetLogicalWidth();
	int h = size.GetHeight() != -1 ? size.GetHeight() : img.GetLogicalHeight();
	SetClientSize(w, h);
	GetSize(&w, &h);
	SetSizeHints(w, h, w, h);
	SetBackgroundStyle(wxBG_STYLE_PAINT);

	Bind(wxEVT_PAINT, &ToggleBitmap::OnPaint, this);
	Bind(wxEVT_LEFT_DOWN, &ToggleBitmap::OnMouseEvent, this);
#ifdef _WIN32
	// Tensho (2.7): hover do botão fantasma
	Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent &) { hover = true; Refresh(false); });
	Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &) { hover = false; Refresh(false); });
	theme_listener = tensho::theme::AddListener([this] { Refresh(false); });
#endif
}

#ifdef _WIN32
ToggleBitmap::~ToggleBitmap() { tensho::theme::RemoveListener(theme_listener); }
#endif

void ToggleBitmap::OnMouseEvent(wxMouseEvent &) {
	if (command.Validate(context))
		command(context);
	Refresh(false);
}

void ToggleBitmap::OnPaint(wxPaintEvent &) {
	wxAutoBufferedPaintDC dc(this);
#ifdef _WIN32
	if (tensho::theme::Modern()) {
		// Tensho (2.7): toggle fantasma, como os outros botões: sem caixa, hover em surface2, ligado em acento a ~18 %
		auto const& p = tensho::theme::Ui();
		bool active = command.IsActive(context);
		wxGCDC gdc(dc);
		wxColour bg = GetParent()->GetBackgroundColour();
		gdc.SetBackground(wxBrush(bg));
		gdc.Clear();
		wxColour fill = active ? tensho::skin::Blend(p.surface, p.accent, hover ? 0.28 : 0.18) : hover ? p.surface2 : bg;
		wxSize sz = GetClientSize();
		gdc.SetPen(*wxTRANSPARENT_PEN);
		gdc.SetBrush(wxBrush(fill));
		gdc.DrawRoundedRectangle(0, 0, sz.x, sz.y, FromDIP(6));
		wxBitmapBundle b = tensho::icons::Bundle(command.name(), 16, active);
		if (b.IsOk()) {
			wxBitmap bmp = b.GetBitmapFor(this);
			gdc.DrawBitmap(bmp, (sz.x - bmp.GetLogicalWidth()) / 2, (sz.y - bmp.GetLogicalHeight()) / 2, true);
			return;
		}
		wxBitmap img = imgs.GetBitmapFor(this);
		gdc.DrawBitmap(img, (sz.x - img.GetLogicalWidth()) / 2, (sz.y - img.GetLogicalHeight()) / 2, true);
		return;
	}
#endif

	// Get background color
	wxColour bgColor = command.IsActive(context) ? wxColour(0,255,0) : wxColour(255,0,0);
	wxColor sysCol = wxSystemSettings::GetColour(wxSYS_COLOUR_BTNHIGHLIGHT);
#ifdef _WIN32
	if (tensho::theme::IsDark()) sysCol = tensho::theme::Ui().surface2; // Tensho: o realce claro do sistema estoura no escuro
#endif
	bgColor.Set(
		(sysCol.Red() + bgColor.Red()) / 2,
		(sysCol.Green() + bgColor.Green()) / 2,
		(sysCol.Blue() + bgColor.Blue()) / 2);

	dc.SetPen(*wxTRANSPARENT_PEN);
	dc.SetBrush(wxBrush(bgColor));
	dc.DrawRectangle(wxPoint(0, 0), GetClientSize());

	wxBitmap img = imgs.GetBitmapFor(this);
	wxSize excess = (GetClientSize() - img.GetLogicalSize()) / 2;
	dc.DrawBitmap(img, excess.GetX(), excess.GetY(), true);
}
