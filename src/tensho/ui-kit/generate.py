#!/usr/bin/env python3
"""Gera ../ui_kit_data.inc a partir de index.html, kit.css, kit.js, preview.lua e layouts/*.json desta pasta.
Os layouts viram um script `window.__tensho_layouts = {id: layout}` (layouts.js, gerado aqui e embutido).

Os arquivos viram vetores de bytes (sem limite de tamanho de literal do MSVC) e são embutidos no binário;
lua_ui.cpp monta a página inline (NavigateToString). Rode depois de mexer nesta pasta:
    python src/tensho/ui-kit/generate.py
"""
from pathlib import Path

here = Path(__file__).resolve().parent
out = here.parent / "ui_kit_data.inc"
import json

lines = ["// Gerado por ui-kit/generate.py; não edite à mão.", ""]
layouts = {}
for f in sorted((here / "layouts").glob("*.json")):
    layouts[f.stem] = json.loads(f.read_text(encoding="utf-8"))   # falha na hora se o JSON estiver quebrado
layouts_js = ("window.__tensho_layouts = " + json.dumps(layouts, ensure_ascii=False, separators=(",", ":")) + ";\n").encode("utf-8")
for name in ("index.html", "kit.css", "layouts.js", "kit.js", "preview.lua"):
    data = layouts_js if name == "layouts.js" else (here / name).read_bytes().replace(b"\r\n", b"\n")
    ident = name.replace(".", "_").replace("-", "_")
    lines.append(f"static const unsigned char kUiKit_{ident}[] = {{")
    for i in range(0, len(data), 24):
        lines.append("  " + ",".join(str(b) for b in data[i:i + 24]) + ",")
    lines.append("  0};")
    lines.append(f"static const size_t kUiKit_{ident}_size = {len(data)};")
    lines.append("")
out.write_text("\n".join(lines), encoding="utf-8")
print(f"{out}")
