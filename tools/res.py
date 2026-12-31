#!/usr/bin/env python3
"""Fonts, languages and the list of IDs for the SPI flash (src/codeplug/res.h).

  python tools/res.py build [--ids calls|names|none] [--csv FILE] [--nxdn FILE] [--countries "Canada,China"]
  python tools/res.py texts                   only the languages: languages/en.json and the CPS's, after a text was changed
  python tools/res.py write [--port COM23]     what differs, a minute and a half for everything; cut off, run it again
  python tools/res.py list  [--port COM23]     what the radio has

build: all files into build/res, and flash.bin, a picture of the 4 MB with them in it (tools/uishot.py draws from it). The
fonts and IDs are only made again when something they come from changed. IDs: RadioID's lists, downloaded unless --csv and
--nxdn name them or they are in build/res already (--new: download again). OPENDMR: where OpenDMR is."""
import argparse, base64, collections, glob, hashlib, json, os, re, struct, sys, time, zlib
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); OUT = os.path.join(ROOT, "build", "res")
O = os.environ.get("OPENDMR", os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "OpenDMR")); FONTS = O + "/tools/fonts/"
DIRECTORY = 0x060000
HOLES = (0x0E1, 0x0E5, 0x0EF, 0x0F5, 0x10C, 0x11F, 0x121, 0x122, 0x15C, 0x300)      # sectors that are the bootloader's: res.c. Files' places count without them
PLACES = [(0x062000, 0x400000 - 4096 * len(HOLES))]
TEXT_MOST, WIDEST = 39, 40


def where(at):
    """The address in the flash of a place in the directory."""
    for h in HOLES:
        if at >> 12 >= h: at += 4096
    return at


def runs(at, n):
    """[(address in the flash, from, to)]: the pieces in which n bytes lie there."""
    out = []
    for i in range(0, n, 4096):
        a, e = where(at + i), min(n, i + 4096)
        if out and out[-1][0] + i - out[-1][1] == a: out[-1][2] = e
        else: out.append([a, i, e])
    return out


def gather(flash, at, n): return b"".join(bytes(flash[a:a + e - i]) for a, i, e in runs(at, n))


def fnv(s):
    h = 2166136261
    for b in s.encode(): h = (h ^ b) * 16777619 & 0xFFFFFFFF
    return h


# ---- fonts ----
def latin_codes(cmap):
    spans = ((0xA0, 0x24F), (0x370, 0x3FF), (0x400, 0x52F), (0x1E00, 0x1EFF), (0x20AC, 0x20AC), (0x2013, 0x2014))
    return [c for a, b in spans for c in range(a, b + 1) if c in cmap]


def gb2312():
    """The punctuation and full width letters (rows 1 to 3), kana (4, 5), and the characters, most used first."""
    t = {}
    for hi in range(0xA1, 0xF8):
        for lo in range(0xA1, 0xFF):
            try: t[ord(bytes([hi, lo]).decode("gb2312"))] = hi - 0xA0
            except UnicodeDecodeError: pass
    order = [ord(c) for l in open(FONTS + "han_frequency.txt", encoding="utf-8") if not l.startswith("#") for c in l.strip()]
    return [c for c, r in t.items() if r < 6], [c for c in order if t.get(c, 0) >= 16]


def font_file(size, px, ttf, weight, latin, codes):
    """Glyphs on the baseline of the Latin font of the firmware, whose size is `latin`."""
    from PIL import Image, ImageDraw, ImageFont
    f = ImageFont.truetype(FONTS + "ttf/" + ttf, px)
    if "Roboto" in ttf: f.set_variation_by_name(weight)
    else: f.set_variation_by_axes([weight])
    ascent = ImageFont.truetype(FONTS + "ttf/RobotoCondensed-VF.ttf", latin).getmetrics()[0]
    codes = sorted(set(codes)); glyphs, pixels, seen = bytearray(), bytearray(), {}
    for c in codes:
        x0, y0, x1, y1 = f.getbbox(chr(c), anchor="ls"); w, h = max(0, x1 - x0), max(0, y1 - y0)
        assert w <= WIDEST and h < 256
        bits = bytearray()
        if w and h:
            im = Image.new("L", (w, h), 0); ImageDraw.Draw(im).text((-x0, -y0), chr(c), font=f, fill=255, anchor="ls"); px_ = im.tobytes()
            for y in range(h):
                r = [(v * 3 + 127) // 255 for v in px_[y * w:y * w + w]] + [0] * (-w % 4)
                bits += bytes(r[i] << 6 | r[i + 1] << 4 | r[i + 2] << 2 | r[i + 3] for i in range(0, len(r), 4))
        at = seen.setdefault(bytes(bits), len(pixels))
        if at == len(pixels): pixels += bits
        glyphs += struct.pack("<BBbbI", w, h, x0, ascent + y0, round(f.getlength(chr(c))) | at << 8)
    pages = sorted({c >> 8 for c in codes}); page = bytearray(b"\xff" * 256); parts = bytearray(); n = 0
    assert len(pages) < 255
    have = set(codes)
    for i, p in enumerate(pages):
        page[p] = i
        for q in range(4):
            there = sum(1 << b for b in range(64) if (p << 8 | q << 6 | b) in have)
            parts += struct.pack("<QHH", there, n, 0); n += bin(there).count("1")
    head = 16 + 256 + len(parts)
    parts += bytes(-head % 4); head = 16 + 256 + len(parts)
    return struct.pack("<4sBBHII", b"BT9F", 1, size, len(codes), head, head + len(glyphs)) + page + parts + glyphs + pixels


def fonts():
    from fontTools.ttLib import TTFont
    cmap = TTFont(FONTS + "ttf/RobotoCondensed-VF.ttf").getBestCmap(); latin = latin_codes(cmap)
    signs, han = gb2312()
    out = {}
    for size, weight in ((14, "Regular"), (16, "Bold"), (26, "Bold")): out[f"latin{size}"] = lambda s=size, w=weight: font_file(s, s, "RobotoCondensed-VF.ttf", w, s, latin)
    for size, px, weight, many in ((14, 14, 400, None), (16, 15, 700, None), (26, 26, 700, 2500)):
        out[f"han{size}"] = lambda s=size, p=px, w=weight, m=many: font_file(s, p, "NotoSansSC-GB2312-VF.ttf", w, s, signs + han[:m])
    return out, "".join(map(chr, latin)), "".join(map(chr, sorted(signs + han)))


# ---- languages ----
def texts():
    """The firmware's texts: name -> English, src/ui/text.h"""
    return dict(re.findall(r'^    X\((\w+), "((?:[^"\\]|\\.)*)"\)', open(os.path.join(ROOT, "src", "ui", "text.h"), encoding="utf-8").read(), re.M))


SPEC = re.compile(r"%[-+ #0-9.l]*[a-zA-Z%]")


def languages():
    """The files of languages/, English first. That one has the radio's texts from src/ui/text.h: what a translator starts from."""
    path = lambda c: os.path.join(ROOT, "languages", c + ".json"); en = json.load(open(path("en"), encoding="utf-8")); now = {**en, "strings": texts()}
    if now != en or list(now["strings"]) != list(en["strings"]): open(path("en"), "w", encoding="utf-8", newline="\n").write(json.dumps(now, ensure_ascii=False, indent=1) + "\n")
    return [now] + [json.load(open(p, encoding="utf-8")) for p in sorted(glob.glob(path("*"))) if os.path.basename(p) != "en.json"]


def language_file(path):
    j = json.load(open(path, encoding="utf-8")); english = texts(); s = j["strings"]; bad = []
    assert j["format"] == 1 and len(j["code"].encode()) < 8 and len(j["name"].encode()) < 24 and len(j["english_name"].encode()) < 16
    for k, v in s.items():
        if k not in english: bad.append(f"{k}: the firmware has no such text")
        elif SPEC.findall(v) != SPEC.findall(english[k]): bad.append(f"{k}: {v!r} must have {SPEC.findall(english[k])}")
        if len(v.encode()) > TEXT_MOST: bad.append(f"{k}: {len(v.encode())} bytes, {TEXT_MOST} at most")
    if bad: sys.exit(os.path.basename(path) + ":\n" + "\n".join(bad))
    cps = j.get("cps", {}); en = languages()[0]["cps"]; places = lambda v: sorted(re.findall(r"\{\d\}", v))
    bad = [f"cps {k}: " + ("there is no such text" if k not in en else f"{v!r} must have {places(en[k])}") for k, v in cps.items() if k not in en or places(v) != places(en[k])]
    if bad: sys.exit(os.path.basename(path) + ":\n" + "\n".join(bad))
    left = [k for k in english if k not in s] + ["cps " + k for k in en if k not in cps]
    if left: print(f"{j['code']}: in English still: {', '.join(left)}")
    rows = sorted((fnv(k), v) for k, v in s.items())
    assert len({h for h, _ in rows}) == len(rows)
    at, places, body = 56 + 8 * len(rows), b"", b""
    for h, v in rows: places += struct.pack("<IHH", h, at + len(body), 0); body += v.encode() + b"\0"
    return struct.pack("<4sBBH8s24s16s", b"BT9L", 1, 0, len(rows), j["code"].encode(), j["name"].encode(), j["english_name"].encode()) + places + body


# ---- IDs ----
def ids_file(a):
    sys.path.insert(0, O + "/tools/ids")
    import id_db
    rows = id_db.load(a.csv, a.countries); nxdn = id_db.load(a.nxdn, None, True)
    votes = collections.defaultdict(collections.Counter)
    for r in rows: votes[r[0] // 10000][r[5]] += 1
    most = {p: c.most_common(1)[0][0] for p, c in votes.items()}       # a country is what the ID begins with: it takes no room
    name = (lambda s: s) if a.ids == "names" else lambda s: ""
    rows = [(r[0], r[1], name(r[2]), "", "", "") for r in nxdn] + [(r[0], r[1], name(r[2]), "", "", most[r[0] // 10000]) for r in rows]
    base, body, header, stats = id_db.build(rows)
    print(f"{len(rows)} IDs, {len(nxdn)} of them NXDN")
    return header[:80] + body


def download(a):
    import urllib.request
    for what in ("csv", "nxdn"):
        path = os.path.join(OUT, "user.csv" if what == "csv" else "nxdn.csv")
        if getattr(a, what): continue
        if a.new or not os.path.exists(path):
            url = "https://radioid.net/static/" + os.path.basename(path); print("downloading", url, flush=True)
            data = urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"}), timeout=120).read()
            assert data.startswith(b"RADIO_ID"), "not RadioID's list"
            open(path, "wb").write(data)
        setattr(a, what, path)


# ---- together ----
def cached(name, stamp, make):
    """The file as it was made last, if what it comes from is the same."""
    path, mark = os.path.join(OUT, name + ".bin"), hashlib.sha1(stamp).hexdigest(); note = path + ".from"
    if os.path.exists(path) and os.path.exists(note) and open(note).read() == mark: return open(path, "rb").read()
    print("making", name, flush=True)
    data = make(); open(path, "wb").write(data); open(note, "w").write(mark)
    return data


def lay(files):
    """[(kind, name, data)] -> [(kind, name, address, data)]: the largest first, each where the least is left over."""
    free = [list(p) for p in PLACES]; out = []
    for kind, name, data in sorted(files, key=lambda f: -len(f[2])):
        size = -(-len(data) // 4096) * 4096
        fit = [p for p in free if p[1] - p[0] >= size]
        if not fit: sys.exit(f"no room for {name}, {size >> 10} KB; free: {', '.join(str((b - a) >> 10) + ' KB' for a, b in free)}. Fewer IDs: --ids calls, or --countries")
        p = min(fit, key=lambda p: p[1] - p[0])
        if kind == "IDS ": p[1] -= size; at = p[1]            # at the end: when the list grows, the others stay where they are
        else: at = p[0]; p[0] += size
        out.append((kind, name, at, data))
    return out, free


def directory(files, turn, stamp):
    b = struct.pack("<4sBBHI", b"BT9R", 2, len(files), 0, turn)
    e = b"".join(struct.pack("<4s12sIIII", k.encode(), n.encode(), at, len(d), zlib.crc32(d), stamp) for k, n, at, d in files)
    return (b + struct.pack("<I", zlib.crc32(e, zlib.crc32(b))) + e).ljust(4096, b"\xff")


def build(a):
    os.makedirs(OUT, exist_ok=True)
    make, latin, han = fonts()
    me = open(os.path.abspath(__file__), "rb").read(); part = lambda b, e: me[me.index(b):me.index(e)]
    files = [("FONT", n, cached(n, part(b"# ---- fonts", b"# ---- languages") + n.encode(), f)) for n, f in make.items()]
    for p in sorted(glob.glob(os.path.join(ROOT, "languages", "*.json"))):
        if os.path.basename(p) != "en.json": files.append(("LANG", json.load(open(p, encoding="utf-8"))["code"], language_file(p)))
    if a.ids != "none":
        download(a)
        stamp = part(b"# ---- IDs", b"# ---- together") + repr((a.ids, a.countries)).encode() + b"".join(open(p, "rb").read() for p in (a.csv, a.nxdn))
        files.append(("IDS ", "all", cached("ids", stamp, lambda: ids_file(a))))
    import sats
    young = os.path.exists(sats.TLE) and time.time() - os.path.getmtime(sats.TLE) < 12 * 3600
    try: files.append(("SATS", "amateur", sats.build(young)))
    except OSError as e: print(f"no new orbits: {e}"); files.append(("SATS", "amateur", sats.build(True)))
    patch = os.path.join(ROOT, "ref", "si4732-ssb.bin")       # the broadcast receiver's sidebands. Not ours to give away, so not in the repository
    if os.path.exists(patch): d = open(patch, "rb").read(); files.append(("SSB ", d[-2:].hex().upper(), d))
    placed, free = lay(files)
    json.dump([(k, n, at) for k, n, at, _ in placed], open(os.path.join(OUT, "files.json"), "w"))
    flash = bytearray(b"\xff" * 0x400000)
    for k, n, at, d in placed:
        for a, i, e in runs(at, len(d)): flash[a:a + e - i] = d[i:e]
        open(os.path.join(OUT, f"{n}.bin" if k != "LANG" else f"lang-{n}.bin"), "wb").write(d); print(f"{k} {n:8} {at:06X} {len(d) / 1024:7.1f} KB")
    flash[DIRECTORY:DIRECTORY + 4096] = directory(placed, 1, int(time.strftime("%Y%m%d")))
    open(os.path.join(OUT, "flash.bin"), "wb").write(flash)
    print("free:", ", ".join(f"{(e - s) >> 10} KB at {s:06X}" for s, e in free))
    texts_for_cps(); for_cps(latin, han, {n: d for k, n, d in files if k == "FONT"})


def texts_for_cps(a=None):
    """cps/js/texts.js: languages/ as the programming software has them."""
    if a: languages(); [language_file(p) for p in glob.glob(os.path.join(ROOT, "languages", "*.json"))]
    with open(os.path.join(ROOT, "cps", "js", "texts.js"), "w", encoding="utf-8", newline="\n") as o:
        o.write("/* Made by tools/res.py from languages/. Do not edit. */\nconst CP_LANGUAGES = [\n%s];\n" % ",\n".join(json.dumps(j, ensure_ascii=False) for j in languages()))


def for_cps(latin, han, fonts):
    """What the programming software has of all this: cps/js/data.js, and the fonts themselves in fonts.js, which it loads when they are needed."""
    js, say = os.path.join(ROOT, "cps", "js"), lambda x: json.dumps(x, ensure_ascii=False)
    with open(os.path.join(js, "data.js"), "w", encoding="utf-8", newline="\n") as o:
        o.write("/* Made by tools/res.py. Do not edit. */\n/* What a name may have, beside ASCII, with which font */\nconst CP_GLYPHS = {latin: %s,\n han: %s};\n" % (say(latin), say(han)))
        o.write("const CP_SATELLITES = [\n%s];\n" % ",\n".join(json.dumps(s) for s in json.load(open(os.path.join(ROOT, "tools", "satellites.json"), encoding="utf-8"))["satellites"]))
        o.write("const CP_FONTS = %s;\n" % say([[n, len(d), zlib.crc32(d)] for n, d in fonts.items()]))
    def packed(d): c = zlib.compressobj(9, zlib.DEFLATED, -15); return base64.b64encode(c.compress(d) + c.flush()).decode()
    with open(os.path.join(js, "fonts.js"), "w", encoding="ascii", newline="\n") as o:
        o.write("/* Made by tools/res.py. Do not edit. */\nconst CP_FONT_DATA = {\n%s};\n" % ",\n".join(f'{n}: "{packed(d)}"' for n, d in fonts.items()))


def write(a):
    from radio import Bar, Monitor, open_port
    names = json.load(open(os.path.join(OUT, "files.json"))); flash = open(os.path.join(OUT, "flash.bin"), "rb").read()
    count = flash[DIRECTORY + 5]; want = []
    for i in range(count):
        k, n, at, length, crc, stamp = struct.unpack_from("<4s12sIIII", flash, DIRECTORY + 16 + 32 * i)
        want.append((k.decode(), n.rstrip(b"\0").decode(), at, gather(flash, at, length), stamp))
    with open_port(a.port) as p:
        m = Monitor(p); m.wait_up(5)
        t0 = time.monotonic(); again = []
        have = [flash_dir(m, DIRECTORY + 4096 * i) for i in (0, 1)]      # dump ends at 115200
        m.cmd(f"baud {a.baud}"); time.sleep(.05); p.baudrate = a.baud; m.wait_up(2)
        try:
            crc = lambda at, n: int(m.cmd(f"sum {at:#x} {n}", 10)[0], 16)
            def sector(at, data):
                data = data.ljust(4096, b"\xff")
                for tries in range(4):
                    m.seq += 1
                    if tries: p.reset_input_buffer()
                    p.write(f"\n{m.seq} res {at:#x} {zlib.crc32(data):#x}\n".encode())
                    try:
                        s = m.line(time.monotonic() + 3)
                        if s != "#ready": raise IOError(s)
                        p.write(data); s = m.line(time.monotonic() + 3)
                        if s == f"={m.seq} OK": return
                    except (IOError, TimeoutError) as e: s = str(e)
                    again.append(f"{at:06X} {s}")
                    time.sleep(1.2)
                raise IOError(f"{at:06X}: {s}")
            turns = [h[0] if h else 0 for h in have]; new = 0 if turns[0] <= turns[1] else 1
            pad = lambda d: d.ljust(-(-len(d) // 4096) * 4096, b"\xff")
            def differs(f):
                at, d = f[2], pad(f[3])
                return [a + k for a, i, e in runs(at, len(d)) if crc(a, e - i) != zlib.crc32(d[i:e]) for k in range(0, e - i, 4096) if crc(a + k, 4096) != zlib.crc32(d[i + k:i + k + 4096])]
            todo = {i: differs(f) for i, f in enumerate(want)}
            stale = [f for i, f in enumerate(want) if todo[i]]; good = [f for i, f in enumerate(want) if not todo[i]]
            files = [(k, n, at, d) for k, n, at, d, _ in want]; stamp = want[0][4] if want else 0
            now = directory(files, 0, stamp)
            if not stale and any(h and h[1] == now[16:] for h in have) and have[1 - new][1] == now[16:]: print("nothing to write"); return
            turn = max(turns) + 1
            if stale:                                        # first, nothing of what is about to change is in use
                sector(DIRECTORY + 4096 * new, directory([f[:4] for f in good], turn, stamp)); m.cmd("resload", 5); new ^= 1; turn += 1
                put = sorted(s for v in todo.values() for s in v); left = set(put)
                for b in sorted({s & ~0xFFFF for s in put}):
                    if all(b + i in left for i in range(0, 0x10000, 4096)): m.cmd(f"wipe {b:#x}", 5)
                bar = Bar(len(put), "files")
                for i, s in enumerate(put): sector(s, flash[s:s + 4096]); bar.at(i + 1)
                print()
                bad = [f[1] for f in stale if differs(f)]
                if bad: sys.exit("not as sent: " + ", ".join(bad) + "; run it again")
            sector(DIRECTORY + 4096 * new, directory(files, turn, stamp)); m.cmd("resload", 5)
            print(f"{len(want)} files, {sum(len(v) for v in todo.values()) * 4} KB written, {time.monotonic() - t0:.0f} s, at {p.baudrate} baud" + (f", {len(again)} sectors sent again, first {again[0]}" if again else ""))
        finally:
            try: m.cmd("baud 115200")
            except Exception: time.sleep(5.5)
            time.sleep(.05); p.baudrate = 115200


def flash_dir(m, at):
    """A directory sector: (turn, entries padded to its end), None if it is not whole."""
    b = m.dump("spi", at, 4096)
    if b[:5] != b"BT9R\x02": return None
    n = 16 + 32 * b[5]
    if zlib.crc32(b[16:n], zlib.crc32(b[:12])) != struct.unpack_from("<I", b, 12)[0]: return None
    return struct.unpack_from("<I", b, 8)[0], b[16:]


def show(a):
    from radio import Monitor, open_port
    with open_port(a.port) as p: print("\n".join(Monitor(p).cmd("res")) or "nothing")


def main():
    s = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); c = s.add_subparsers(required=True)
    x = c.add_parser("build"); x.set_defaults(f=build)
    x.add_argument("--ids", choices=("calls", "names", "none"), default="names"); x.add_argument("--csv"); x.add_argument("--nxdn"); x.add_argument("--countries"); x.add_argument("--new", action="store_true")
    c.add_parser("texts").set_defaults(f=texts_for_cps)
    for n, f in (("write", write), ("list", show)): x = c.add_parser(n); x.set_defaults(f=f); x.add_argument("--port", default=os.environ.get("BT9000_PORT", "COM23")); x.add_argument("--baud", type=int, default=921600)
    a = s.parse_args(); a.f(a)


if __name__ == "__main__": main()
