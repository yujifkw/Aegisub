#!/usr/bin/env python3
"""Gera ../icons_data.inc a partir dos SVG desta pasta (Tabler Icons, MIT; ver LICENSE-tabler.txt).

Guarda só o miolo de cada SVG (as formas), sem o <svg> externo e sem o quadrado invisivel do Tabler;
quem monta o SVG completo (traço, cor, espessura) é icons.cpp. Rode depois de mexer nesta pasta:
    python src/tensho/icons/generate.py
"""
import re, sys
from pathlib import Path

here = Path(__file__).resolve().parent
out = here.parent / "icons_data.inc"
lines = ["// Gerado por icons/generate.py; não edite à mão.", ""]
for f in sorted(here.glob("*.svg")):
    text = f.read_text(encoding="utf-8")
    m = re.search(r"<svg[^>]*>(.*)</svg>", text, re.S)
    if not m:
        sys.exit(f"{f.name}: sem <svg>")
    body = re.sub(r'<path stroke="none" d="M0 0h24v24H0z" fill="none"\s*/>', "", m.group(1))
    body = re.sub(r"\s+", " ", body).strip()
    assert ")SVG\"" not in body
    lines.append(f'{{"{f.stem}", R"SVG({body})SVG"}},')
out.write_text("\n".join(lines) + "\n", encoding="utf-8")
print(f"{out}: {len(lines) - 2} icones")
