#!/usr/bin/env python3
"""make_office_fonts.py -- the fonts of Writer and Sheets.

    apt install fonts-croscore fonts-crosextra-carlito python3-fonttools
    python3 tools/make_office_fonts.py

Documents name the fonts of Windows. These are free fonts whose letters
have exactly the same widths, so lines and pages break where Word breaks
them: Arimo for Arial, Tinos for Times New Roman, Cousine for Courier New,
Carlito for Calibri. All four are under the SIL Open Font License 1.1.

Each is cut down to Latin, Greek, Cyrillic and the signs documents use,
without hinting and layout tables. A changed font may not keep a reserved
name (Carlito is one), so they are called Haven Sans, Haven Serif, Haven
Mono and Haven Calm inside.
"""
import os
from fontTools import subset
from fontTools.ttLib import TTFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = "/usr/share/fonts/truetype/"
FAM = [("sans", "Haven Sans", "croscore/Arimo", ("writer", "sheets")), ("serif", "Haven Serif", "croscore/Tinos", ("writer",)),
       ("mono", "Haven Mono", "croscore/Cousine", ("writer",)), ("calm", "Haven Calm", "crosextra/Carlito", ("writer", "sheets"))]
STYLES = [("", "Regular"), ("b", "Bold"), ("i", "Italic"), ("z", "BoldItalic")]
RANGES = [(0x20, 0x7E), (0xA0, 0x17F), (0x192, 0x192), (0x218, 0x21B), (0x2C6, 0x2DD), (0x300, 0x304), (0x308, 0x308), (0x384, 0x3CE), (0x401, 0x45F),
          (0x490, 0x491), (0x1E80, 0x1E85), (0x1E9E, 0x1E9E), (0x2010, 0x2027), (0x2030, 0x203A), (0x2044, 0x2044), (0x2070, 0x208E),
          (0x20A0, 0x20BF), (0x2100, 0x2126), (0x2150, 0x215E), (0x2190, 0x2199), (0x21D0, 0x21D4), (0x2200, 0x22C5), (0x2300, 0x2302),
          (0x25A0, 0x25CF), (0x2600, 0x266F), (0x2713, 0x2717), (0xF000, 0xF0FF), (0xFFFD, 0xFFFD)]


def main():
    uni = [c for a, b in RANGES for c in range(a, b + 1)]
    total = 0
    for short, name, src, apps in FAM:
        for suffix, style in STYLES:
            f = TTFont(SRC + "%s-%s.ttf" % (src, style))
            o = subset.Options()
            o.hinting = False
            o.layout_features = []
            o.drop_tables += ["GSUB", "GPOS", "GDEF", "kern", "DSIG", "FFTM", "meta", "gasp"]
            o.name_IDs = [0, 1, 2, 3, 4, 6, 13, 14]
            o.notdef_outline = True
            s = subset.Subsetter(o)
            s.populate(unicodes=uni)
            s.subset(f)
            nice = {"BoldItalic": "Bold Italic"}.get(style, style)
            for r in list(f["name"].names):
                v = {1: name, 2: nice, 3: name + " " + nice, 4: name + " " + nice, 6: name.replace(" ", "") + "-" + style}.get(r.nameID)
                if v:
                    r.string = v
            for a in apps:
                p = os.path.join(ROOT, "apps", a, short[:5] + suffix + ".ttf")
                f.save(p)
            n = os.path.getsize(p)
            total += n
            print("%-10s %6d KB, %d glyphs, upem %d, hhea %d %d %d" % (os.path.basename(p), n // 1024, f["maxp"].numGlyphs, f["head"].unitsPerEm,
                  f["hhea"].ascent, f["hhea"].descent, f["hhea"].lineGap))
    print("%d KB" % (total // 1024))


if __name__ == "__main__":
    main()
