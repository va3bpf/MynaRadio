/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Pages to objects and back. A plain script, so that the CPS also runs from a file. What this version does not know is
   kept: an unknown enum's number stays a number, `spare` and a variant of an unknown mode stay as bytes, an unknown
   setting stays {key, raw}. Text that does not fit is cut between characters. */
const CP = (() => {
  const PAGE = 4096, HEAD = 16, MAGIC = 0x50395442, F = CP_FORMAT;
  const SIZE = {u8: 1, u16: 2, u32: 4, tone: 2, text: 1, raw: 1};
  const table = name => { const t = F.tables.find(t => t.name === name || t.id === name); if (!t) throw new Error("no table " + name); return t; };
  const crcTable = Uint32Array.from({length: 256}, (_, i) => { for (let k = 0; k < 8; k++) i = i & 1 ? i >>> 1 ^ 0xEDB88320 : i >>> 1; return i; });
  const crc32 = (...parts) => { let c = ~0; for (const p of parts) for (const b of p) c = crcTable[(c ^ b) & 255] ^ c >>> 8; return ~c >>> 0; };

  function text(bytes) {
    const end = bytes.indexOf(0);
    return new TextDecoder().decode(end < 0 ? bytes : bytes.subarray(0, end));
  }
  function textBytes(s, n) {
    const out = new Uint8Array(n);
    let at = 0;
    for (const c of String(s ?? "")) { const b = new TextEncoder().encode(c); if (at + b.length > n) break; out.set(b, at); at += b.length; }
    return out;
  }
  /* 88.5, "D023N", "D023I", or null for none */
  const tone = v => !(v >> 14) ? null : v >> 14 === 1 ? (v & 0x3FFF) / 10 : "D" + (v & 0x3FFF).toString(8).padStart(3, "0") + (v >> 14 === 2 ? "N" : "I");
  function toneValue(t) {
    if (t === null || t === undefined || t === "") return 0;
    const m = /^D([0-7]{3})([NI])$/.exec(t);
    if (m) return (m[2] === "N" ? 0x8000 : 0xC000) | parseInt(m[1], 8);
    const v = Math.round(Number(t) * 10);
    if (!(v > 0 && v < 0x4000)) throw new Error("tone " + t);
    return 0x4000 | v;
  }
  const bitNames = f => typeof f.bits === "string" ? F.enums[f.bits] : f.bits;

  function one(f, v) {
    if (f.type === "tone") return tone(v);
    if (f.enum) return F.enums[f.enum][v] ?? v;
    if (f.bits) { const o = [], names = bitNames(f); for (let i = 0; i < 32; i++) if (v >>> i & 1) o.push(names[i] ?? i); return o; }
    if (f.bias) return v ? v - f.bias : null;
    return v;
  }
  function value(f, x, where) {
    let v;
    if (f.type === "tone") v = toneValue(x);
    else if (f.enum) v = typeof x === "number" ? x : x === undefined ? 0 : F.enums[f.enum].indexOf(x);
    else if (f.bits) v = (x ?? []).reduce((a, b) => { const i = typeof b === "number" ? b : bitNames(f).indexOf(b); if (i < 0) throw new Error(where + ": " + b); return (a | 1 << i) >>> 0; }, 0);
    else if (f.bias) v = x === null || x === undefined ? 0 : x + f.bias;
    else v = x ?? 0;
    if (!Number.isInteger(v) || v < 0 || v >= 2 ** (8 * SIZE[f.type])) throw new Error(where + ": " + x);
    return v;
  }
  const get = (d, at, t) => t === "u32" ? d.getUint32(at, true) : t === "u8" ? d.getUint8(at) : d.getUint16(at, true);
  const set = (d, at, t, v) => t === "u32" ? d.setUint32(at, v, true) : t === "u8" ? d.setUint8(at, v) : d.setUint16(at, v, true);

  function read(fields, b, o = {}) {
    const d = new DataView(b.buffer, b.byteOffset, b.byteLength);
    for (const f of fields) {
      if (f.type === "variant") {
        const kind = Object.entries(f.of).find(([, v]) => v.modes.includes(o[f.by])), part = b.subarray(f.at, f.at + f.n);
        o[f.name] = kind ? read(kind[1].fields, part) : [...part];
        const used = kind ? kind[1].fields.reduce((n, x) => Math.max(n, x.at + SIZE[x.type] * (x.n ?? 1)), 0) : f.n;
        if (kind && part.subarray(used).some(x => x)) o[f.name].rest = [...part.subarray(used)];      /* a newer version's */
      } else if (f.type === "text") o[f.name] = text(b.subarray(f.at, f.at + f.n));
      else if (f.type === "raw") { const r = b.subarray(f.at, f.at + f.n); if (r.some(x => x)) o[f.name] = [...r]; }
      else if (f.n) { const list = Array.from({length: f.n}, (_, i) => one(f, get(d, f.at + i * SIZE[f.type], f.type))); while (list.length && !list.at(-1)) list.pop(); o[f.name] = list; }
      else o[f.name] = one(f, get(d, f.at, f.type));
    }
    return o;
  }
  function write(fields, o, b, where) {
    const d = new DataView(b.buffer, b.byteOffset, b.byteLength);
    for (const f of fields) {
      const x = o[f.name], w = where + "." + f.name;
      if (f.type === "variant") {
        const kind = Object.entries(f.of).find(([, v]) => v.modes.includes(o[f.by])), part = b.subarray(f.at, f.at + f.n);
        if (Array.isArray(x)) part.set(x.slice(0, f.n));
        else if (kind && x) { write(kind[1].fields, x, part, w); if (x.rest) part.set(x.rest, f.n - x.rest.length); }
      } else if (f.type === "text") b.set(textBytes(x, f.n), f.at);
      else if (f.type === "raw") b.set((x ?? []).slice(0, f.n), f.at);
      else if (f.n) { if ((x ?? []).length > f.n) throw new Error(w + ": more than " + f.n); (x ?? []).forEach((v, i) => set(d, f.at + i * SIZE[f.type], f.type, value(f, v, w))); }
      else set(d, f.at, f.type, value(f, x, w));
    }
    return b;
  }
  const decode = (name, bytes) => read(table(name).fields, bytes);
  const encode = (name, o) => { const t = table(name); return write(t.fields, o, new Uint8Array(t.size), name); };

  /* The settings: {name: value}, unknown ones in `more`. */
  function decodeSettings(b) {
    const o = {more: []};
    for (let at = 0; at + 3 <= b.length; at += 3 + b[at + 2]) {
      const key = b[at] | b[at + 1] << 8, raw = b.slice(at + 3, at + 3 + b[at + 2]), k = F.settings.keys.find(k => k.key === key);
      if (!key) break;
      if (!k) o.more.push({key, raw: [...raw]});
      else if (k.type === "text") o[k.name] = text(raw);
      else if (k.type === "raw") o[k.name] = [...raw];
      else o[k.name] = raw.reduceRight((v, x) => v * 256 + x, 0);
    }
    return o;
  }
  function encodeSettings(o) {
    const out = [], put = (key, raw) => out.push(key & 255, key >> 8, raw.length, ...raw);
    for (const k of F.settings.keys) {
      const v = o[k.name];
      if (v === undefined) continue;
      if (k.type === "text") { const b = textBytes(v, k.n), end = b.indexOf(0); put(k.key, end < 0 ? b : b.slice(0, end)); }
      else if (k.type === "raw") put(k.key, v);
      else put(k.key, Array.from({length: SIZE[k.type]}, (_, i) => Math.floor(v / 256 ** i) & 255));
    }
    for (const m of o.more ?? []) put(m.key, m.raw);
    if (out.length > PAGE - HEAD) throw new Error("the settings: over a page");
    const b = new Uint8Array(PAGE - HEAD);
    b.set(out);
    return b;
  }

  /* A page as it is in the flash: null if it is not one, or damaged. */
  function openPage(b) {
    const d = new DataView(b.buffer, b.byteOffset, PAGE);
    if (d.getUint32(0, true) !== MAGIC || d.getUint32(12, true) !== crc32(b.subarray(0, 12), b.subarray(HEAD, PAGE))) return null;
    return {table: b[4], page: b[5], version: b[6], size: b[7] * 4, sequence: d.getUint32(8, true), content: b.subarray(HEAD, PAGE)};
  }
  function records(name, content) { const t = table(name); return Array.from({length: t.per_page}, (_, i) => decode(name, content.subarray(i * t.size, (i + 1) * t.size))); }
  function content(name, list) { const t = table(name), b = new Uint8Array(PAGE - HEAD); list.forEach((o, i) => b.set(encode(name, o), i * t.size)); return b; }
  return {format: F, table, crc32, decode, encode, decodeSettings, encodeSettings, openPage, records, content};
})();
if (typeof module !== "undefined") module.exports = CP;
