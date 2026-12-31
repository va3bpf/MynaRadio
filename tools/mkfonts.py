#!/usr/bin/env python3
"""src/ui/fonts from OpenDMR's generator and TrueType files (OPENDMR: where it is; nothing is written there).
What these lack - Chinese, Cyrillic, accents - is in the SPI flash: tools/res.py."""
import glob, os, re, sys
O = os.environ.get("OPENDMR", os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "OpenDMR")); T = O + "/tools/fonts/"
SRC = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "src"); OUT = os.path.join(SRC, "ui", "fonts")
gen = open(T + "mkfont.py", encoding="utf-8").read().replace('#include "hw.h"\n', "")
NUM = ["--chars", "0123456789.-:", "--licence", "OFL-Saira.txt"]
for f in glob.glob(OUT + "/*.c"): os.remove(f)
for size, name, ttf, weight, more in ((40, "saira40", "Saira-VF.ttf", "SemiBold", NUM), (22, "saira22", "Saira-VF.ttf", "SemiBold", NUM),
        (20, "saira20", "Saira-VF.ttf", "SemiBold", NUM), (14, "roboto14", "RobotoCondensed-VF.ttf", "Regular", []),
        (16, "roboto16", "RobotoCondensed-VF.ttf", "Bold", []), (26, "roboto26", "RobotoCondensed-VF.ttf", "Bold", []), (38, "roboto38", "RobotoCondensed-VF.ttf", "Bold", [])):
    sys.argv = ["mkfont.py", T + "ttf/" + ttf, str(size), "font_" + name, "--weight", weight, *more]
    g = {"__name__": "mkfont", "__file__": T + "mkfont.py"}
    exec(compile(gen, "mkfont.py", "exec"), g); g["OUT_DIR"] = OUT; g["main"]()
    if more is NUM:                                          # every digit, and the dash for one still to be typed, as wide as the widest
        path = os.path.join(OUT, name + ".c"); c = open(path, encoding="utf-8").read()
        glyph = re.compile(r"\{ (\d+), (\d+), (-?\d+), (-?\d+), (\d+), (\d+) \}, // ([-0-9])$", re.M)
        wide = max(int(m[5]) for m in glyph.finditer(c))
        c = glyph.sub(lambda m: "{ %s, %s, %d, %s, %d, %s }, // %s" % (m[1], m[2], int(m[3]) + (wide - int(m[5])) // 2, m[4], wide, m[6], m[7]), c)
        open(path, "w", encoding="utf-8", newline="\n").write(c)


# The system menu's icons, OpenDMR's (tools/image/mkicons.py draws them), as a font: A the first of MENU_ in view.h
g = {"__name__": "mkicons", "__file__": O + "/tools/image/mkicons.py"}
exec(compile(open(g["__file__"], encoding="utf-8").read(), "mkicons.py", "exec"), g)
icons = [g["drawn"](g[n]) for n in ("freq_detect", "zone", "contacts", "last_heard", "rssi", "tools", "general", "inbox", "sound", "display", "contact", "about")]
bits = bytearray()
for im in icons:
    px = [(v + 8) // 17 for v in im.tobytes()]
    bits += bytes(px[i] << 4 | px[i + 1] for i in range(0, len(px), 2))
with open(os.path.join(OUT, "icons.c"), "w", encoding="utf-8", newline="\n") as o:
    o.write('/* Made by tools/mkfonts.py from OpenDMR\'s tools/image/mkicons.py. Do not edit. */\n#include "font.h"\n')
    o.write("static const uint8_t bitmap[] = {" + ",".join(map(str, bits)) + "};\n")
    o.write("static const font_glyph_t glyphs[] = {" + ",".join("{40,40,0,0,40,%d}" % (800 * i) for i in range(len(icons))) + "};\n")
    o.write("const font_t font_icons = {.line_height = 40, .ascent = 40, .first = 'A', .count = %d, .glyphs = glyphs, .bitmap = bitmap};\n" % len(icons))
print("icons", len(icons), "of", len(bits), "bytes")
