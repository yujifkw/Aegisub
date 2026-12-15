// Tensho Edition: ganchos do visual novo (2.3c) para os arquivos originais do Aegisub. Fora do Windows tudo
// vale "visual clássico", para o fork continuar compilando nas outras plataformas.

#pragma once

#include <wx/colour.h>

#ifdef _WIN32
#include "theme.h"

namespace tensho {

/// Visual novo ligado (qualquer tema menos o `classico`).
inline bool Modern() { return theme::Modern(); }

namespace grid {
/// Folga extra de cada linha da grade, em px (opção `Tensho/Grid/Row Padding`); 0 no visual clássico.
int RowPadding();
/// Cor do texto do cabeçalho da grade.
wxColour HeaderText();
}

}
#else
namespace tensho {
inline bool Modern() { return false; }
namespace grid {
inline int RowPadding() { return 0; }
inline wxColour HeaderText() { return wxColour(); }
}
}
#endif
