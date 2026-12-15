// Tensho Edition: ganchos do visual novo (ver modern.h).

#include "modern.h"

#include "options.h"

#include <libaegisub/exception.h>

#include <algorithm>

namespace tensho::grid {

int RowPadding() {
	if (!Modern()) return 0;
	try { return std::clamp<int>(static_cast<int>(OPT_GET("Tensho/Grid/Row Padding")->GetInt()), 0, 24); }
	catch (agi::Exception const&) { return 4; }
}

wxColour HeaderText() { return theme::Ui().text2; }

}
