#!/usr/bin/env python3
"""schema.json -> src/codeplug/cp_format.h (the firmware's) and cps/js/format.js (the programming software's).
`gen.py --check`: are both up to date?"""
import json, os, sys
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
C, JS = os.path.join(ROOT, "src", "codeplug", "cp_format.h"), os.path.join(ROOT, "cps", "js", "format.js")
SIZE = {"u8": 1, "u16": 2, "u32": 4, "tone": 2, "text": 1, "raw": 1}
CTYPE = {"u8": "uint8_t", "u16": "uint16_t", "u32": "uint32_t", "tone": "uint16_t", "text": "char", "raw": "uint8_t"}
PAGE, HEAD = 4096, 16


def field(f, enums, tables, where):
    """[name, type, how many?, {more}?] -> a dict."""
    name, kind, rest = f[0], f[1], list(f[2:])
    more = rest.pop() if rest and isinstance(rest[-1], dict) else {}
    d = {"name": name, "type": kind, **more}
    if rest: d["n"] = rest[0]
    if kind in ("text", "raw"): assert "n" in d, (where, name)
    assert kind == "variant" or kind in SIZE, (where, name, kind)
    if "enum" in d: assert d["enum"] in enums, (where, name)
    if isinstance(d.get("bits"), str): assert d["bits"] in enums and len(enums[d["bits"]]) <= 8 * SIZE[kind], (where, name)
    if "ref" in d: assert tables[d["ref"]] < 1 << 8 * SIZE[kind], (where, name, "too small for its reference")
    return d


def lay(fields, size, enums, tables, where, room=False):
    at, out = 0, []
    for f in fields:
        d = field(f, enums, tables, where)
        if d["type"] == "variant":
            align, length = 4, d["n"]
            d["of"] = {k: {"modes": v["modes"], "fields": lay(v["fields"], length, enums, tables, f"{where}.{k}", True)} for k, v in d["of"].items()}
        else: align = SIZE[d["type"]]; length = align * d.get("n", 1)
        assert at % align == 0, (where, d["name"], f"at {at}: not aligned")
        d["at"] = at; at += length; out.append(d)
    assert at == size or room and at <= size, (where, f"{at} bytes, not {size}")
    return out


def load(path=os.path.join(ROOT, "tools", "codeplug", "schema.json")):
    s = json.load(open(path, encoding="utf-8"))
    counts = {t["name"]: t["count"] for t in s["tables"]}
    tables, ids, first = [], {s["settings"]["id"]}, 0
    for t in s["tables"]:
        assert t["id"] not in ids and 0 < t["id"] < 255 and t["size"] % 4 == 0; ids.add(t["id"])
        per = (PAGE - HEAD) // t["size"]
        pages = -(-t["count"] // per)
        tables.append({**t, "fields": lay(t["fields"], t["size"], s["enums"], counts, t["name"]), "per_page": per, "pages": pages, "first": first})
        first += pages
    keys = [k[0] for k in s["settings"]["keys"]]
    assert len(set(keys)) == len(keys) and min(keys) > 0
    s["settings"]["first"] = first
    s["tables"], s["pages"] = tables, first + 1
    s["settings"]["keys"] = [{"key": k[0], **field(k[1:], s["enums"], counts, "settings")} for k in s["settings"]["keys"]]
    assert s["pages"] + 8 <= s["sectors"], "too few sectors left to change them in turn"
    return s


def c_fields(fields, indent="    "):
    o = []
    for f in fields:
        note = [f"0: default, else + {f['bias']}"] if "bias" in f else []
        if "enum" in f: note.append("CP_" + f["enum"].upper() + "_")
        if "ref" in f: note.append(f"{f['ref']}, from 1; 0: none")
        if isinstance(f.get("bits"), str): note.append(f"1 << CP_{f['bits'].upper()}_")
        elif "bits" in f: note.append("the enum above")
        if f["type"] == "variant":
            o.append(f"{indent}union {{")
            for k, v in f["of"].items(): o += [f"{indent}    struct {{", *c_fields(v["fields"], indent + "        "), f"{indent}    }} {k};"]
            o += [f"{indent}    uint8_t raw[{f['n']}];", f"{indent}}} {f['name']};"]
            continue
        o.append(f"{indent}{CTYPE[f['type']]} {f['name']}{'[%d]' % f['n'] if 'n' in f else ''};" + (f"   /* {'; '.join(note)} */" if note else ""))
    return o


def c(s):
    o = ["/* Made by tools/codeplug/gen.py from schema.json. Do not edit. */", "#pragma once", "#include <stddef.h>", "#include <stdint.h>", "",
         f"#define CP_VERSION {s['version']}", f"#define CP_BASE    0x{s['base']:06X}u", f"#define CP_SECTORS {s['sectors']}", f"#define CP_PAGES   {s['pages']}      /* of all tables */", ""]
    for name, vals in s["enums"].items():
        o.append("enum { " + ", ".join(f"CP_{name.upper()}_{v.upper().replace('.', '_')} = {i}" for i, v in enumerate(vals) if v) + " };")
    o += ["", "/* A tone: its kind, and tenths of a Hz or the code as a number. */", "#define CP_TONE_KIND  0xC000u", "#define CP_TONE_CTCSS 0x4000u", "#define CP_TONE_DCS_N 0x8000u", "#define CP_TONE_DCS_I 0xC000u", ""]
    for t in s["tables"]:
        N = t["name"].upper()
        for f in t["fields"]:
            if isinstance(f.get("bits"), list): o.append("enum { " + ", ".join(f"CP_{N}_{b.upper()} = {1 << i}" for i, b in enumerate(f["bits"])) + " };")
        o += [f"struct cp_{t['name']} {{", *c_fields(t["fields"]), "};", f"_Static_assert(sizeof(struct cp_{t['name']}) == {t['size']}, \"{t['name']}\");"]
        o += [f"_Static_assert(offsetof(struct cp_{t['name']}, {f['name']}) == {f['at']}, \"{t['name']}.{f['name']}\");" for f in t["fields"]] + [""]
    o.append("enum cp_table { " + ", ".join([f"CP_{t['name'].upper()} = {t['id']}" for t in s["tables"]] + [f"CP_SETTINGS = {s['settings']['id']}"]) + " };")
    o += ["/* id, bytes, how many, a page, pages, the first of them among all */", "#define CP_TABLES(X) \\"]
    o += [f"    X({t['id']}, {t['size']}, {t['count']}, {t['per_page']}, {t['pages']}, {t['first']}) \\" for t in s["tables"]]
    o += [f"    X({s['settings']['id']}, 0, 0, 0, 1, {s['settings']['first']})", "", "/* The settings' keys */"]
    o.append("enum cp_key { " + ", ".join(f"CP_KEY_{k['name'].upper()} = {k['key']}" for k in s["settings"]["keys"]) + " };")
    return "\n".join(o) + "\n"


def js(s):
    codec = open(os.path.join(ROOT, "tools", "codeplug", "codec.js"), encoding="utf-8").read()
    data = {k: s[k] for k in ("version", "base", "sectors", "pages", "enums", "tables", "settings")}
    return "/* Made by tools/codeplug/gen.py from schema.json and codec.js. Do not edit. */\nconst CP_FORMAT = " + json.dumps(data, separators=(",", ":")) + ";\n" + codec


if __name__ == "__main__":
    s = load()
    for path, text in ((C, c(s)), (JS, js(s))):
        if "--check" in sys.argv:
            if not os.path.exists(path) or open(path, encoding="utf-8").read() != text: sys.exit(f"{path} is not what schema.json says: run tools/codeplug/gen.py")
        else:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            open(path, "w", encoding="utf-8", newline="\n").write(text)
    print(f"{len(s['tables']) + 1} tables, {s['pages']} pages of {s['sectors']} sectors")
