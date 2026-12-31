/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Fonts, languages and the list of IDs in the radio's flash: their directory, where they go, and a language's file. The same
   as tools/res.py (tests/test_cps.py compares them) */
const Res = (() => {
  const DIRECTORY = 0x060000, SECTOR = 4096, HOLES = [0x0E1, 0x0E5, 0x0EF, 0x0F5, 0x10C, 0x11F, 0x121, 0x122, 0x15C, 0x300], PLACES = [[0x062000, 0x400000 - 4096 * HOLES.length]], ROOM = PLACES.reduce((n, [a, b]) => n + b - a, 0), MOST = 32;
  const utf8 = new TextEncoder(), up = n => Math.ceil(n / SECTOR) * SECTOR, id = f => f.kind + "." + f.name, today = () => { const d = new Date(); return d.getFullYear() * 10000 + (d.getMonth() + 1) * 100 + d.getDate(); };
  const text = b => new TextDecoder().decode(b.subarray(0, b.indexOf(0) < 0 ? b.length : b.indexOf(0)));

  /* The sectors in HOLES are the bootloader's and never written; the places of files count as if they were not there.
     where: the address in the flash. runs: the pieces in which n bytes lie there, [address, from, to] */
  const where = at => { for (const h of HOLES) if (at >> 12 >= h) at += SECTOR; return at; };
  function runs(at, n) {
    const out = [];
    for (let i = 0; i < n; i += SECTOR) { const a = where(at + i), last = out.at(-1), end = Math.min(n, i + SECTOR); if (last && last[0] + i - last[1] === a) last[2] = end; else out.push([a, i, end]); }
    return out;
  }

  function openDirectory(b) {                               // {turn, files}; null: not one, or damaged
    const d = new DataView(b.buffer, b.byteOffset, b.byteLength), n = b[5];
    if (text(b.subarray(0, 4)) !== "BT9R" || b[4] !== 2 || n > MOST || d.getUint32(12, true) !== CP.crc32(b.subarray(0, 12), b.subarray(16, 16 + 32 * n))) return null;
    return {turn: d.getUint32(8, true), files: Array.from({length: n}, (_, i) => { const at = 16 + 32 * i, u = k => d.getUint32(at + k, true); return {kind: text(b.subarray(at, at + 4)).trim(), name: text(b.subarray(at + 4, at + 16)), at: u(16), length: u(20), crc: u(24), stamp: u(28)}; })};
  }
  const newest = list => list.reduce((a, b) => !b ? a : !a || (b.turn - a.turn | 0) > 0 ? b : a, null);
  function directory(files, turn) {
    const b = new Uint8Array(SECTOR).fill(0xFF), d = new DataView(b.buffer);
    b.fill(0, 0, 16 + 32 * files.length); b.set(utf8.encode("BT9R")); b[4] = 2; b[5] = files.length; d.setUint32(8, turn, true);
    files.forEach((f, i) => { const at = 16 + 32 * i; b.set(utf8.encode(f.kind.padEnd(4)), at); b.set(utf8.encode(f.name), at + 4); [f.at, f.length, f.crc, f.stamp].forEach((v, k) => d.setUint32(at + 16 + 4 * k, v, true)); });
    d.setUint32(12, CP.crc32(b.subarray(0, 12), b.subarray(16, 16 + 32 * files.length)), true);
    return b;
  }
  function gaps(files) {                                    // [[from, to], ...] in the order of PLACES
    const out = [];
    for (const [a, z] of PLACES) {
      let at = a;
      for (const f of files.filter(f => f.at >= a && f.at < z).sort((x, y) => x.at - y.at)) { if (f.at > at) out.push([at, f.at]); at = Math.max(at, f.at + up(f.length)); }
      if (at < z) out.push([at, z]);
    }
    return out;
  }
  /* What becomes of `files` with changes [{kind, name, data}], data null: away with it. {files: all there will be, put: those
     to write, with data, keep: those that stay as and where they are}. The largest first, each where the least is left over. */
  function plan(files, changes) {
    const now = new Map(files.map(f => [id(f), f])), real = [];
    for (const c of changes) {
      const f = now.get(id(c)), crc = c.data && CP.crc32(c.data);
      if (c.data ? f && f.length === c.data.length && f.crc === crc : !f) continue;
      now.delete(id(c));
      if (c.data) real.push({kind: c.kind, name: c.name, length: c.data.length, crc, stamp: c.stamp ?? today(), data: c.data});
    }
    const keep = [...now.values()], free = gaps(keep), put = [];
    for (const f of real.sort((a, b) => b.length - a.length)) {
      const size = up(f.length), p = free.filter(([a, b]) => b - a >= size).sort((x, y) => x[1] - x[0] - (y[1] - y[0]))[0];
      if (!p) throw Object.assign(new Error("noRoom"), {more: [f.name, size >> 10, Math.max(0, ...free.map(([a, b]) => b - a)) >> 10]});
      if (f.kind === "IDS") { p[1] -= size; f.at = p[1]; } else { f.at = p[0]; p[0] += size; }      // at the end: when the list grows, the others stay where they are
      put.push(f);
    }
    if (keep.length + put.length > MOST) throw Object.assign(new Error("noRoom"), {more: ["", 0, 0]});
    return {files: [...keep, ...put], put, keep, gone: files.length - keep.length};
  }

  /* ---- a language: languages/zh.json and others. What is wrong in one is left out, so that it is shown in English ---- */
  const TEXT_MOST = 39, SPEC = /%[-+ #0-9.l]*[a-zA-Z%]/g, specs = s => String(s.match(SPEC) ?? "");
  const fnv = s => { let h = 2166136261; for (const b of utf8.encode(s)) h = Math.imul(h ^ b, 16777619) >>> 0; return h; };
  const long = s => utf8.encode(s).length, ENGLISH = CP_LANGUAGES[0], places = s => String(s.match(/\{\d\}/g)?.sort() ?? "");
  function fault(k, v) {                                    // of a text of the radio; "" for none
    if (!Object.hasOwn(ENGLISH.strings, k)) return "?";
    if (typeof v !== "string" || specs(v) !== specs(ENGLISH.strings[k])) return `${v} ≠ ${ENGLISH.strings[k]}`;
    if (long(v) > TEXT_MOST) return `${v}: ${long(v)} > ${TEXT_MOST}`;
    const no = [...v].filter(c => (c < " " || c > "~") && !CP_GLYPHS.latin.includes(c) && !CP_GLYPHS.han.includes(c));
    return no.length ? `${v}: ${[...new Set(no)].join(" ")}` : "";
  }
  const wrong = j => [...Object.entries(j.strings ?? {}).map(([k, v]) => [k, fault(k, v)]), ...Object.entries(j.cps ?? {}).map(([k, v]) => ["cps " + k, !Object.hasOwn(ENGLISH.cps, k) ? "?" : typeof v !== "string" || places(v) !== places(ENGLISH.cps[k]) ? `${v} ≠ ${ENGLISH.cps[k]}` : ""])].filter(x => x[1]);
  const good = j => Object.entries(j.strings ?? {}).filter(([k, v]) => !fault(k, v));
  function language(j) {                                    // the file for the radio
    const rows = good(j).map(([k, v]) => [fnv(k), utf8.encode(v)]).sort((a, b) => a[0] - b[0]), start = 56 + 8 * rows.length;
    const out = new Uint8Array(start + rows.reduce((n, [, v]) => n + v.length + 1, 0)), d = new DataView(out.buffer);
    out.set(utf8.encode("BT9L")); out[4] = 1; d.setUint16(6, rows.length, true); out.set(utf8.encode(j.code), 8); out.set(utf8.encode(j.name), 16); out.set(utf8.encode(j.english_name), 40);
    let at = start;
    rows.forEach(([h, v], i) => { d.setUint32(56 + 8 * i, h, true); d.setUint16(60 + 8 * i, at, true); out.set(v, at); at += v.length + 1; });
    return out;
  }
  const done = j => Math.floor(100 * good(j).length / Object.keys(ENGLISH.strings).length), doneCps = j => Math.floor(100 * Object.keys(j.cps ?? {}).filter(k => k in ENGLISH.cps).length / Object.keys(ENGLISH.cps).length);
  /* The fonts without which it cannot be read: "latin", "han" */
  const needs = j => { const s = good(j).map(x => x[1]).join("") + j.name; return ["latin", "han"].filter(f => [...s].some(c => c > "~" && CP_GLYPHS[f].includes(c) && (f === "latin" || !CP_GLYPHS.latin.includes(c)))); };

  /* ---- the fonts: a megabyte, so read when they are needed ---- */
  let loading = null;
  async function font(name) {
    await (loading ??= new Promise((yes, no) => { const s = document.createElement("script"); s.src = "js/fonts.js"; s.onload = yes; s.onerror = () => { loading = null; no(new Error("js/fonts.js")); }; document.head.append(s); }));
    const packed = Uint8Array.from(atob(CP_FONT_DATA[name]), c => c.charCodeAt(0));
    const b = new Uint8Array(await new Response(new Blob([packed]).stream().pipeThrough(new DecompressionStream("deflate-raw"))).arrayBuffer()), [, length, crc] = CP_FONTS.find(f => f[0] === name);
    if (b.length !== length || CP.crc32(b) !== crc) throw new Error("js/fonts.js");
    return b;
  }

  /* ---- the whole flash, 4 MB: a backup ---- */
  function openBackup(b) {                                  // {pages, records: how many pages are there, files: with data}
    if (b.length !== 0x400000) throw new Error("notBackup");
    const best = {}, pages = {}, F = CP.format;
    for (let i = 0; i < F.sectors; i++) { const p = CP.openPage(b.subarray(F.base + 4096 * i, F.base + 4096 * (i + 1))), k = p && p.table + "." + p.page; if (p && (!best[k] || (p.sequence - best[k].sequence | 0) > 0)) best[k] = p; }
    for (const [t, p] of Model.pageList()) pages[t + "." + p] = best[t + "." + p]?.content ?? new Uint8Array(4080);
    const dir = newest([0, 1].map(i => openDirectory(b.subarray(DIRECTORY + SECTOR * i, DIRECTORY + SECTOR * (i + 1)))));
    const files = (dir?.files ?? []).map(f => ({...f, data: Firmware.join(...runs(f.at, f.length).map(([a, i, e]) => b.subarray(a, a + e - i)))})).filter(f => CP.crc32(f.data) === f.crc);
    return {pages, found: Object.keys(best).length, files};
  }
  return {DIRECTORY, SECTOR, where, runs, ROOM, up, id, openDirectory, newest, directory, plan, language, wrong, done, doneCps, needs, font, openBackup};
})();
