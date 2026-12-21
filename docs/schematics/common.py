"""Shared helpers for the hardware figures (schemdraw).

Run the figure scripts via the Makefile in this folder:
    make            # regenerate all SVG + PNG files in ../img
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

import schemdraw
import schemdraw.elements as elm

IMG_DIR = Path(__file__).resolve().parent.parent / "img"
DATE = "2026-12-13"

# Colour code used in all figures (signal type)
C_PWR = "#c62828"  # +12 V supply
C_GND = "#212121"  # ground
C_ANA = "#1565c0"  # analog (NTC, reference, pressure)
C_D12 = "#ef6c00"  # 12 V open-collector digital (needs divider)
C_D33 = "#2e7d32"  # 3.3 V logic digital
C_ESP = "#6a1b9a"  # ESP32 drive outputs (phase 2)
C_OPT = "#9e9e9e"  # optional / not populated
C_BOX = "#455a64"  # board outlines

schemdraw.config(fontsize=11, lw=1.4)


def label(d: schemdraw.Drawing, xy, text, **kw):
    """Place free text at an absolute position."""
    kw.setdefault("halign", "left")
    kw.setdefault("valign", "center")
    loc = kw.pop("loc", None)
    return d.add(elm.Label().at(xy).label(text, loc=loc, **kw))


def box(d: schemdraw.Drawing, x1, y1, x2, y2, color=C_BOX, ls="-", lw=1.6, fill=None):
    r = elm.Rect(corner1=(x1, y1), corner2=(x2, y2)).at((0, 0)).theta(0).color(color).linestyle(ls).linewidth(lw)
    if fill:
        r = r.fill(fill)
    return d.add(r)


def line(d: schemdraw.Drawing, a, b, color=C_GND, lw=None, ls="-"):
    ln = elm.Line().at(a).to(b).color(color).linestyle(ls)
    if lw:
        ln = ln.linewidth(lw)
    return d.add(ln)


def title_block(d: schemdraw.Drawing, title: str, phase: str, note: str = ""):
    """Add a title block below the drawing content."""
    bb = d.get_bbox()
    x0, y0 = bb.xmin, bb.ymin - 1.0
    width = max(bb.xmax - bb.xmin, 14)
    box(d, x0, y0, x0 + width, y0 - 2.4, color=C_BOX, lw=1.2)
    label(d, (x0 + 0.3, y0 - 0.55), title, fontsize=13)
    label(
        d,
        (x0 + 0.3, y0 - 1.25),
        f"Sage Barista Touch BES880 – external heater controller  |  {phase}  |  {DATE}",
        fontsize=10,
    )
    label(
        d,
        (x0 + 0.3, y0 - 1.9),
        "Verify pin numbers on your board revision before soldering." + (f"  {note}" if note else ""),
        fontsize=10,
        color=C_PWR,
    )


def legend(d: schemdraw.Drawing, x, y, items):
    """items: list of (colour, text)."""
    for i, (c, t) in enumerate(items):
        yy = y - i * 0.6
        line(d, (x, yy), (x + 1.0, yy), color=c, lw=3)
        label(d, (x + 1.3, yy), t, fontsize=10)


def save(d: schemdraw.Drawing, name: str):
    IMG_DIR.mkdir(parents=True, exist_ok=True)
    out = IMG_DIR / f"{name}.svg"
    d.save(str(out))
    # Opaque white background, so the figures stay readable in dark-mode viewers.
    svg = out.read_text(encoding="utf-8")
    svg = re.sub(r"(<svg\b[^>]*>)", r'\1\n <rect width="100%" height="100%" fill="#ffffff"/>', svg, count=1)
    out.write_text(svg, encoding="utf-8")
    print(f"wrote {out}", file=sys.stderr)
