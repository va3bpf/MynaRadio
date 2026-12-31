/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* A codeplug in the programming software: {channel: [ , record, ...], contact: [...], ..., settings: {}}. A record's place
   in its array is its number, from 1; an empty one is not there. No page and no radio here: tests/test_cps.py runs it. */
const Model = (() => {
  const TABLES = CP.format.tables.map(t => t.name), S = CP.format.settings;
  const OWN = ["moved", "writing"];                         // settings that are the firmware's business only
  const CONTENT = 4080;
  const STEPS = [0.01, 0.1, 1, 2.5, 5, 6.25, 10, 12.5, 20, 25, 50, 100];
  const CTCSS = [67, 69.3, 71.9, 74.4, 77, 79.7, 82.5, 85.4, 88.5, 91.5, 94.8, 97.4, 100, 103.5, 107.2, 110.9, 114.8, 118.8, 123, 127.3, 131.8, 136.5, 141.3, 146.2, 151.4,
    156.7, 159.8, 162.2, 165.5, 167.9, 171.3, 173.8, 177.3, 179.9, 183.5, 186.2, 189.9, 192.8, 196.6, 199.5, 203.5, 206.5, 210.7, 218.1, 225.7, 229.1, 233.6, 241.8, 250.3, 254.1];
  const MODES = ["nfm", "fm", "dmr", "p25", "ysf", "nxdn48", "nxdn96", "dstar", "m17", "am", "usb", "lsb"];
  const isFm = m => m === "nfm" || m === "fm";
  /* As the radio does when the mode changes: 100 Hz for a sideband, not less than 2.5 kHz for the others but AM */
  const stepFor = (mode, step) => ["usb", "lsb"].includes(mode) ? step > 0 && step <= 1 ? step : "0.1" : mode !== "am" && step <= 1 ? "12.5" : step;
  const byNumber = m => ["dmr", "p25", "nxdn48", "nxdn96"].includes(m);      // calls a contact's number
  const defaults = {volume: 9, light_s: 0, brightness: 10, muted: 0, station: 1, gps: 1};

  const clean = (table, o) => CP.decode(table, CP.encode(table, o));        // as it comes back from the radio
  const bytes = (table, o) => o ? CP.encode(table, o) : new Uint8Array(CP.table(table).size);
  const same = (table, a, b) => { const x = bytes(table, a), y = bytes(table, b); return x.every((v, i) => v === y[i]); };
  const numbers = (cp, table) => Object.keys(cp[table]).map(Number);
  const copy = cp => JSON.parse(JSON.stringify(cp), (k, v) => Array.isArray(v) && TABLES.includes(k) ? sparse(v) : v);
  const sparse = list => { const a = []; list.forEach((v, i) => { if (v !== null) a[i] = v; }); return a; };
  function empty() { const cp = {settings: {more: []}}; for (const t of TABLES) cp[t] = []; return cp; }
  function free(cp, table) { for (let n = 1; n <= CP.table(table).count; n++) if (!cp[table][n]) return n; return 0; }

  /* ---- references: every field that has another table's numbers, wherever the format has one ---- */
  function refsOf(fields, o, target, f) {
    for (const x of fields) {
      if (x.type === "variant") {
        const kind = Object.values(x.of).find(v => v.modes.includes(o[x.by]));
        if (kind && o[x.name] && !Array.isArray(o[x.name])) refsOf(kind.fields, o[x.name], target, f);
      } else if (x.ref === target && o[x.name]) {
        if (x.n) o[x.name] = o[x.name].map(f).filter(v => v); else o[x.name] = f(o[x.name]);
      }
    }
  }
  function mapRefs(cp, target, f) {
    for (const t of CP.format.tables) for (const n of numbers(cp, t.name)) refsOf(t.fields, cp[t.name][n], target, f);
    if (target === "station" && cp.settings.station) cp.settings.station = f(cp.settings.station) || 1;
  }
  function users(cp, target, number) {                      // [[table, n], ...]
    const out = [];
    for (const t of CP.format.tables) for (const n of numbers(cp, t.name)) { let hit = false; refsOf(t.fields, cp[t.name][n], target, v => { if (v === number) hit = true; return v; }); if (hit) out.push([t.name, n]); }
    return out;
  }
  function remove(cp, table, list) {
    const gone = new Set(list);
    for (const n of gone) delete cp[table][n];
    mapRefs(cp, table, v => gone.has(v) ? 0 : v);
  }
  /* The records in this order, on the numbers that they have now, or from 1 on. */
  function reorder(cp, table, order, from1 = false) {
    const places = from1 ? order.map((_, i) => i + 1) : [...order].sort((a, b) => a - b), to = new Map(order.map((n, i) => [n, places[i]])), was = cp[table];
    cp[table] = [];
    for (const n of Object.keys(was).map(Number)) cp[table][to.get(n) ?? n] = was[n];
    mapRefs(cp, table, v => to.get(v) ?? v);
    return to;
  }

  /* ---- pages, as the radio has them ---- */
  const pageList = () => [...CP.format.tables.flatMap(t => Array.from({length: t.pages}, (_, p) => [t.id, p])), [S.id, 0]];
  function fromPages(pages) {                               // {"table.page": content}
    const cp = empty();
    for (const t of CP.format.tables) for (let p = 0; p < t.pages; p++) {
      const content = pages[t.id + "." + p];
      for (let i = 0; i < t.per_page; i++) {
        const b = content.subarray(i * t.size, (i + 1) * t.size), n = p * t.per_page + i + 1;
        if (n <= t.count && b.some(x => x)) cp[t.name][n] = CP.decode(t.name, b);
      }
    }
    cp.settings = CP.decodeSettings(pages[S.id + ".0"]);
    for (const k of OWN) delete cp.settings[k];
    return cp;
  }
  function tablePage(cp, t, p) {
    const b = new Uint8Array(CONTENT);
    for (let i = 0; i < t.per_page; i++) { const o = cp[t.name][p * t.per_page + i + 1]; if (o) b.set(CP.encode(t.name, o), i * t.size); }
    return b;
  }
  /* What must be written so that a radio with `pages` has cp. Whom somebody refers to goes first. The settings are always
     the last, with what the firmware keeps in them. */
  function changedPages(cp, pages) {
    const order = ["contact", "station", "reflector", "rx_group", "aprs", "broadcast", "message", "channel", "scan_list", "zone"], out = [];
    for (const name of order) { const t = CP.table(name); for (let p = 0; p < t.pages; p++) { const b = tablePage(cp, t, p), was = pages[t.id + "." + p]; if (b.some((x, i) => x !== was[i])) out.push({table: t.id, page: p, content: b}); } }
    const has = CP.decodeSettings(pages[S.id + ".0"]);
    if (sayKeys(cp.settings) !== sayKeys(has)) {
      const s = {...cp.settings, writing: 1};
      if (has.moved !== undefined) s.moved = has.moved;
      out.push({table: S.id, page: 0, content: CP.encodeSettings(s)});
    }
    return out;
  }
  const keyValues = s => { const o = {}; for (const [k, v] of Object.entries(s)) if (k !== "more" && !OWN.includes(k)) o[k] = JSON.stringify(v); for (const m of s.more ?? []) o["#" + m.key] = JSON.stringify(m.raw); return o; };
  const sayKeys = s => JSON.stringify(Object.entries(keyValues(s)).sort());

  /* Who changed what since `base`, the state that both sides had: mine, the radio's, or both, and then `choose` says
     which (conflicts: [{table, n, mine, radio}]; a setting's n is its key). A record that both added in the same empty
     place: the radio's goes to another place, with all that refers to it. */
  function merge(base, mine, radio) {
    radio = copy(radio);
    const cp = copy(mine), conflicts = [], taken = [];
    for (const t of ["contact", "channel"]) for (const n of numbers(radio, t)) {
      if (base[t][n] || !mine[t][n] || same(t, mine[t][n], radio[t][n])) continue;
      let k = 0;
      for (let i = 1; i <= CP.table(t).count && !k; i++) if (!mine[t][i] && !radio[t][i] && !base[t][i]) k = i;
      if (!k) continue;                                     // full: a conflict like others
      radio[t][k] = radio[t][n]; delete radio[t][n];
      mapRefs(radio, t, v => v === n ? k : v);
    }
    for (const t of TABLES) for (const n of new Set([...numbers(mine, t), ...numbers(radio, t), ...numbers(base, t)])) {
      const b = base[t][n], m = mine[t][n], r = radio[t][n];
      if (same(t, m, r) || same(t, b, r)) continue;
      if (same(t, b, m)) { put(cp, t, n, r); taken.push([t, n]); } else conflicts.push({table: t, n, mine: m, radio: r});
    }
    const [b, m, r] = [base, mine, radio].map(x => keyValues(x.settings));
    for (const k of new Set([...Object.keys(m), ...Object.keys(r), ...Object.keys(b)])) {
      if (m[k] === r[k] || b[k] === r[k]) continue;
      if (b[k] === m[k]) { putKey(cp, k, r[k]); taken.push(["settings", k]); } else conflicts.push({table: "settings", n: k, mine: m[k], radio: r[k]});
    }
    return {cp, conflicts, taken};
  }
  function put(cp, t, n, o) { if (o) cp[t][n] = JSON.parse(JSON.stringify(o)); else delete cp[t][n]; }
  function putKey(cp, k, v) {
    if (k[0] !== "#") { if (v === undefined) delete cp.settings[k]; else cp.settings[k] = JSON.parse(v); return; }
    cp.settings.more = (cp.settings.more ?? []).filter(m => m.key !== Number(k.slice(1)));
    if (v !== undefined) cp.settings.more.push({key: Number(k.slice(1)), raw: JSON.parse(v)});
  }
  function choose(cp, conflict, radio) { if (!radio) return; if (conflict.table === "settings") putKey(cp, conflict.n, conflict.radio); else put(cp, conflict.table, conflict.n, conflict.radio); }
  /* What a file, or a new codeplug, does not say about the radio itself stays as it is there. */
  function fill(cp, radio) {
    cp = copy(cp);
    if (!cp.station.some(s => s && (s.call || s.dmr_id))) { cp.station = copy(radio).station; if (radio.settings.station) cp.settings.station = radio.settings.station; }
    for (const [k, v] of Object.entries(keyValues(radio.settings))) if (keyValues(cp.settings)[k] === undefined) putKey(cp, k, v);
    return cp;
  }
  const equal = (a, b) => TABLES.every(t => [...new Set([...numbers(a, t), ...numbers(b, t)])].every(n => same(t, a[t][n], b[t][n]))) && sayKeys(a.settings) === sayKeys(b.settings);
  const isEmpty = cp => TABLES.every(t => t === "station" || !numbers(cp, t).length);

  /* ---- what the radio would not do, or not as meant: [{table, n, stop, key, more}]; key: of the interface's texts ---- */
  const fonts = {latin: true, han: true};                    // what the radio has; until one is connected: all
  const strange = s => [...new Set([...(s ?? "")].filter(c => (c < " " || c > "~") && !Object.keys(fonts).some(f => fonts[f] && CP_GLYPHS[f].includes(c))))].join("");
  const sends = hz => hz >= 144e6 && hz <= 148e6 || hz >= 430e6 && hz <= 450e6;
  function whom(cp, c) {                                    // why this channel cannot call its contact; "" if it can
    if (!byNumber(c.mode)) return "";
    if (!c.contact) return "noContact";
    const p = cp.contact[c.contact];
    if (!p) return "contactGone";
    return fits(p, c.mode) ? "" : "contactMode";
  }
  const fits = (p, mode) => p.kind !== "callsign" && (!p.modes?.length || p.modes.includes(mode)) && (mode === "dmr" || p.kind === "group" && p.number <= 65535);
  function check(cp) {
    const out = [], say = (table, n, stop, key, more = "") => out.push({table, n, stop, key, more});
    for (const n of numbers(cp, "channel")) {
      const c = cp.channel[n], out_of = hz => hz < 108e6 || hz > 660e6, tx = c.tx_hz || c.rx_hz, only = c.flags?.includes("rx_only");
      if (!c.mode || c.mode === "none") say("channel", n, true, "badMode");
      if (out_of(c.rx_hz)) say("channel", n, true, "badRx", (c.rx_hz / 1e6).toFixed(5));
      if (!only && !sends(tx)) say("channel", n, false, "noTxHere", (tx / 1e6).toFixed(5));
      const w = whom(cp, c);
      if (w && (w !== "noContact" || !only)) say("channel", n, false, w);
      if (isFm(c.mode)) for (const t of [c.rx_tone, c.tx_tone]) if (t && !CTCSS.includes(t)) { say("channel", n, false, "noTone", t); break; }
    }
    const seen = new Map();
    for (const n of numbers(cp, "contact")) {
      const p = cp.contact[n], k = p.kind + "." + (p.kind === "callsign" ? p.call : p.number);
      if (!p.kind || p.kind === "empty") say("contact", n, true, "badKind");
      if ((p.kind === "group" || p.kind === "private") && !(p.number >= 1 && p.number <= 16777215)) say("contact", n, true, "badNumber");
      if (p.kind !== "all" && seen.has(k) && String(cp.contact[seen.get(k)].modes) === String(p.modes)) say("contact", n, false, "twice", seen.get(k));
      seen.set(k, n);
    }
    for (const n of numbers(cp, "zone")) {
      const z = cp.zone[n];
      if (!z.name) say("zone", n, true, "noName");
      if (!z.channels?.length) say("zone", n, false, "emptyZone");
      else if (z.channels.some(c => !cp.channel[c])) say("zone", n, false, "channelGone");
    }
    const own = cp.settings.station || 1, s = cp.station[own];
    if (s && !s.call) say("station", own, false, "noCall");
    if (s && !s.dmr_id) say("station", own, false, "noId");
    if (!s && cp.station.some(x => x)) say("station", own, true, "noStation");
    for (const t of ["channel", "contact", "zone"]) for (const n of numbers(cp, t)) { const x = strange(cp[t][n].name); if (x) say(t, n, false, "noGlyph", x); }
    return out;
  }

  /* ---- the file: JSON, to read and to compare; what is 0 or empty is left out ---- */
  function toFile(cp) {
    const o = {bt9000: CP.format.version};
    const counts0 = t => new Set(CP.table(t).fields.filter(f => f.bias).map(f => f.name));      // 0 is not the default there
    const thin = (t, x) => Object.fromEntries(Object.entries(x).filter(([k, v]) => v !== null && (v !== 0 || counts0(t).has(k)) && v !== "" && v !== "default" && !(Array.isArray(v) && !v.length)).map(([k, v]) => [k, k === "own" && !Array.isArray(v) ? thin2(v) : v]));
    const thin2 = v => Object.fromEntries(Object.entries(v).filter(([, x]) => x !== null && x !== "default"));
    o.settings = {...cp.settings};
    if (!o.settings.more?.length) delete o.settings.more;
    for (const t of TABLES) if (numbers(cp, t).length) o[t] = Object.fromEntries(numbers(cp, t).map(n => [n, thin(t, cp[t][n])]));
    /* a record on a line of its own */
    return JSON.stringify(o, null, 1).replace(/\n {3,}/g, " ").replace(/\n {2}\}/g, " }");
  }
  function fromFile(text) {                                 // throws: "notOurs", "newer", or what is wrong
    let o;
    try { o = JSON.parse(text); } catch (e) { throw new Error("notOurs"); }
    if (!o || typeof o !== "object" || !Number.isInteger(o.bt9000)) throw new Error("notOurs");
    if (o.bt9000 > CP.format.version || Object.keys(o).some(k => !["bt9000", "settings", ...TABLES].includes(k))) throw new Error("newer");
    const cp = empty();
    for (const t of TABLES) for (const [n, r] of Object.entries(o[t] ?? {})) {
      if (!(Number(n) >= 1 && Number(n) <= CP.table(t).count)) throw new Error(`${t} ${n}`);
      const known = CP.table(t).fields.map(f => f.name), odd = Object.keys(r).find(k => !known.includes(k));
      if (odd) throw new Error(`${t} ${n}: ${odd}`);
      cp[t][n] = clean(t, r);
    }
    cp.settings = CP.decodeSettings(CP.encodeSettings(o.settings ?? {}));
    for (const k of OWN) delete cp.settings[k];
    return cp;
  }

  const newChannel = (o = {}) => clean("channel", {name: "", rx_hz: 435000000, tx_hz: 435000000, mode: "nfm", step: stepFor(o.mode, "12.5"), ...o});
  const newContact = (o = {}) => clean("contact", {name: "", kind: "group", number: 0, ...o});
  const newZone = (o = {}) => clean("zone", {name: "", ...o});
  return {TABLES, STEPS, stepFor, CTCSS, MODES, defaults, isFm, byNumber, empty, copy, clean, same, numbers, free, users, remove, reorder, pageList, fromPages, changedPages, merge, choose, fill, equal, isEmpty,
    fonts, strange, sends, whom, fits, check, toFile, fromFile, newChannel, newContact, newZone};
})();
