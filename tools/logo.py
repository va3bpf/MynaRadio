#!/usr/bin/env python3
"""The myna, everywhere it is seen: docs/logo, the CPS's icon, and src/ui/bird.h for the start of the radio.
python tools/logo.py; needs pymupdf and Pillow, and OpenDMR's fonts for the banner"""
import os, pymupdf
from PIL import Image, ImageDraw, ImageFont
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); OUT = os.path.join(ROOT, "docs", "logo")
FONTS = os.environ.get("OPENDMR", os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "OpenDMR")) + "/tools/fonts/ttf/"
DARK, YELLOW, WHITE, CREAM = "#12181f", "#ffc21a", "#ffffff", "#fff0c2"
BACK, BODY = "#08111b", "#24384a"                            # the radio's screen: view.c's BACK, and what stands out from it

def svg(body, ground, r=54):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="240" height="240" viewBox="0 0 240 240"><defs><clipPath id="c"><rect width="240" height="240" rx="{r}"/></clipPath></defs>'
            f'<g clip-path="url(#c)"><rect width="240" height="240" fill="{ground}"/>{body}</g></svg>')
def path(d, fill): return f'<path d="{d}" fill="{fill}"/>'
def line(d, color, w): return f'<path d="{d}" fill="none" stroke="{color}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round"/>'
def dot(x, y, r, fill): return f'<circle cx="{x}" cy="{y}" r="{r:g}" fill="{fill}"/>'
def rect(x, y, w, h, fill, r): return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}"/>'

HEAD = ("M34,240 C32,190 36,150 48,122 C58,99 76,85 98,78 C94,58 102,40 124,28 C121,41 126,48 140,46 C135,55 137,62 148,78 "
        "C158,88 163,98 164,110 L162,140 C158,158 154,176 160,200 C164,216 170,228 178,240 Z")
UPPER, LOWER = "M154,112 C176,92 200,82 222,82 C212,102 190,120 160,130 Z", "M158,134 C178,140 192,150 201,167 C182,169 166,163 155,150 Z"
WAVE = "M176,148 h9 v-25 h14 v46 h14 v-21 h9"

def bird(wave=True, place="translate(-32,22) scale(.98)", s=1.05):
    return (f'<g transform="{place}">' + path(HEAD, DARK) + path(UPPER, WHITE) + path(LOWER, CREAM) + path("M150,108 L166,131 L152,154 Z", DARK)
            + dot(122, 112, 15 * s, WHITE) + dot(122, 112, 9 * s, DARK) + dot(125.2, 108.8, 3 * s, WHITE) + "</g>" + (line(WAVE, DARK, 9.5) if wave else ""))
def mono(ink, paper):
    return svg('<g transform="translate(-32,22) scale(.98)">' + path(HEAD, ink) + path(UPPER, ink) + path(LOWER, ink) + line("M151,113 L158,131 L153,148", paper, 5)
               + dot(122, 112, 15.75, paper) + dot(122, 112, 9.45, ink) + "</g>" + line(WAVE, ink, 9.5), paper)
def radio(wave=DARK, body=DARK):
    """The radio that is the bird"""
    return (rect(112, 14, 14, 70, body, 6) + dot(119, 16, 10, "#e5484d") + rect(22, 64, 112, 164, body, 30) + rect(38, 140, 80, 46, "#38c6f4", 9)
            + "".join(dot(52 + i * 17, 206, 5, "#5b6b7a") for i in range(4)) + path("M130,98 C150,82 170,74 190,74 C180,94 158,109 130,114 Z", WHITE)
            + path("M130,118 C150,122 164,130 173,145 C156,147 142,143 130,134 Z", CREAM) + dot(102, 102, 15.75, WHITE) + dot(102, 102, 9.45, DARK) + dot(105.15, 98.85, 3.15, WHITE)
            + line("M52,163 h9 v-10 h11 v20 h11 v-20 h11 v10 h9", "#0e2233", 5) + line("M184,117 h8 v-19 h12 v36 h12 v-17 h8", wave, 8))

def drawn(s, n):
    """An SVG, n x n; four times as large first"""
    p = pymupdf.open(stream=s.encode(), filetype="svg")[0]; z = 4 * n / p.rect.width
    x = p.get_pixmap(matrix=pymupdf.Matrix(z, z), alpha=True)
    return Image.frombytes("RGBa", (x.width, x.height), x.samples).resize((n, n), Image.LANCZOS).convert("RGBA")
def alone(body): return f'<svg xmlns="http://www.w3.org/2000/svg" width="240" height="240" viewBox="0 0 240 240">{body}</svg>'
def roboto(n, w="Bold"): f = ImageFont.truetype(FONTS + "RobotoCondensed-VF.ttf", n); f.set_variation_by_name(w); return f
def chinese(n): f = ImageFont.truetype(FONTS + "NotoSansSC-GB2312-VF.ttf", n); f.set_variation_by_axes([700]); return f

def banner():
    """GitHub's picture, 1280 x 640"""
    b = Image.new("RGB", (1280, 640), YELLOW); r = drawn(alone(radio()), 564); b.paste(r, (40, 38), r); d = ImageDraw.Draw(b)
    d.text((640, 300), "Myna", font=roboto(190), fill=DARK, anchor="ls")
    d.text((666 + d.textlength("Myna", font=roboto(190)), 300), "八哥", font=chinese(84), fill=DARK, anchor="ls")
    d.text((646, 372), "Teaching an analog radio to speak digital", font=roboto(34, "Regular"), fill=DARK, anchor="ls")
    d.text((646, 436), "DMR · P25 · NXDN · YSF · D-STAR · M17 · FM", font=roboto(29), fill="#5c4300", anchor="ls")
    d.text((646, 480), "Radtel RT-950 Pro / BT-9000", font=roboto(29, "Regular"), fill="#5c4300", anchor="ls")
    return b

def firmware():
    """16 colours, and runs: a byte is the length less one, times 16, and the colour. A run goes on in the next line."""
    r = drawn(alone(radio(YELLOW, BODY)), 192); m = Image.new("RGB", r.size, BACK); m.paste(r, (0, 0), r)
    m = m.crop(r.getchannel("A").point(lambda a: 255 * (a > 8)).getbbox())
    rgb = lambda c: tuple(int(c[k:k + 2], 16) for k in (1, 3, 5))
    colors = [rgb(c) for c in (BACK, BODY, YELLOW, WHITE, CREAM, "#38c6f4", "#0e2233", "#e5484d", "#5b6b7a")]
    colors += [tuple((x + y) // 2 for x, y in zip(rgb(p), rgb(q))) for p, q in ((BACK, BODY), (BACK, YELLOW), (BACK, WHITE), (BACK, CREAM), (BACK, "#e5484d"), (BODY, WHITE), (BODY, "#38c6f4"))]      # for the edges
    near, runs = {}, []
    raw = m.tobytes()
    for c in zip(raw[::3], raw[1::3], raw[2::3]):
        if c not in near: near[c] = min(range(16), key=lambda i: sum((x - y) ** 2 for x, y in zip(c, colors[i])))
        v = near[c]
        if runs and runs[-1][1] == v and runs[-1][0] < 16: runs[-1][0] += 1
        else: runs.append([1, v])
    data = [(n - 1) << 4 | v for n, v in runs]
    rows = "\n".join("    " + " ".join(f"0x{b:02X}," for b in data[i:i + 28]) for i in range(0, len(data), 28))
    with open(os.path.join(ROOT, "src", "ui", "bird.h"), "w", encoding="utf-8", newline="\n") as f:
        f.write(f"/* Generated by tools/logo.py. Do not edit. {len(data)} bytes: runs, their length less one above, the colour below. */\n#define BIRD_W {m.width}\n#define BIRD_H {m.height}\n"
                "static const uint16_t bird_colors[16] = {" + ", ".join(f"0x{r >> 3 << 11 | g >> 2 << 5 | b >> 3:04X}" for r, g, b in colors) + "};\n"
                f"static const uint8_t bird[] = {{\n{rows}\n}};\n")
    print("bird.h:", m.size, len(data), "bytes")

def main():
    os.makedirs(OUT, exist_ok=True)
    small = svg(bird(False, "translate(-38,-22) scale(1.16)", 1.25), YELLOW)
    def put(p, s):
        with open(p, "w", encoding="utf-8", newline="\n") as f: f.write(s + "\n")
    for n, s in {"icon": svg(bird(), YELLOW), "icon-small": small, "mono-black": mono("#000000", "#ffffff"), "mono-white": mono("#ffffff", "#000000"), "radio": svg(radio(), YELLOW)}.items():
        put(os.path.join(OUT, n + ".svg"), s)
    put(os.path.join(ROOT, "cps", "icon.svg"), small)
    drawn(svg(bird(), YELLOW), 512).save(os.path.join(OUT, "icon-512.png"))
    a = [drawn(small, n) for n in (48, 32, 16)]; a[0].save(os.path.join(OUT, "favicon.ico"), sizes=[i.size for i in a], append_images=a[1:])
    banner().save(os.path.join(OUT, "banner.png"))
    firmware()

if __name__ == "__main__": main()
