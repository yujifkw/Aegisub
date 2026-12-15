#!/usr/bin/env python3
"""Gera ../ui_kit_data.inc a partir de index.html, kit.css e kit.js desta pasta.

Os arquivos viram vetores de bytes (sem limite de tamanho de literal do MSVC) e são embutidos no binário;
lua_ui.cpp monta a página inline (NavigateToString). Rode depois de mexer nesta pasta:
    python src/tensho/ui-kit/generate.py
"""
from pathlib import Path

here = Path(__file__).resolve().parent
out = here.parent / "ui_kit_data.inc"
lines = ["// Gerado por ui-kit/generate.py; não edite à mão.", ""]
for name in ("index.html", "kit.css", "kit.js"):
    data = (here / name).read_bytes().replace(b"\r\n", b"\n")
    ident = name.replace(".", "_").replace("-", "_")
    lines.append(f"static const unsigned char kUiKit_{ident}[] = {{")
    for i in range(0, len(data), 24):
        lines.append("  " + ",".join(str(b) for b in data[i:i + 24]) + ",")
    lines.append("  0};")
    lines.append(f"static const size_t kUiKit_{ident}_size = {len(data)};")
    lines.append("")
out.write_text("\n".join(lines), encoding="utf-8")
print(f"{out}")
