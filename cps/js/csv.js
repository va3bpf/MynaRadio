/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* Channels, zones and contacts as CSV, for a spreadsheet or another radio's software. The OpenGD77 CPS's columns, as the OpenDMR
   CPS has them, with ours at the end; read are those files and CHIRP's as well. Columns are found by name, others are left out. */
const Csv = (() => {
  const norm = s => String(s).toLowerCase().replace(/[\s_\-().%]/g, ""), quote = v => { const s = String(v ?? ""); return /[",\r\n]|^\s|\s$/.test(s) ? '"' + s.replace(/"/g, '""') + '"' : s; };
  const text = rows => "\uFEFF" + rows.map(r => r.map(quote).join(",")).join("\r\n") + "\r\n";      // the mark: Excel reads UTF-8
  function rows(bytes) {                                    // [[cell, ...], ...], trimmed; UTF-8, or GBK as Excel writes it on a Chinese PC
    let s, out = [], row = [], cell = "", quoted = false;
    try { s = new TextDecoder("utf-8", {fatal: true}).decode(bytes); } catch (e) { s = new TextDecoder("gb18030").decode(bytes); }
    const first = s.split(/\r?\n/, 1)[0], sep = [",", ";", "\t"].map(c => [c, first.split(c).length]).sort((a, b) => b[1] - a[1])[0][0];
    for (let i = 0; i < s.length; i++) {
      const c = s[i];
      if (quoted) { if (c !== '"') cell += c; else if (s[i + 1] === '"') { cell += '"'; i++; } else quoted = false; }
      else if (c === '"' && !cell.trim()) { quoted = true; cell = ""; }
      else if (c === sep) { row.push(cell); cell = ""; }
      else if (c === "\n" || c === "\r") { if (c === "\r" && s[i + 1] === "\n") i++; row.push(cell); out.push(row); row = []; cell = ""; }
      else cell += c;
    }
    if (cell || row.length) { row.push(cell); out.push(row); }
    return out.map(r => r.map(c => c.trim()));              // empty rows stay, so that a row's number is that in the spreadsheet
  }

  /* ---- out ---- */
  const TYPE = {nfm: "Analogue", fm: "Analogue", dmr: "Digital", p25: "P25", ysf: "YSF", nxdn48: "NXDN", nxdn96: "NXDN", dstar: "D-STAR", m17: "M17", am: "AM", usb: "USB", lsb: "LSB"}, KIND = {group: "Group", private: "Private", all: "AllCall"};
  const CHANNELS = ["Channel Number", "Channel Name", "Channel Type", "Rx Frequency", "Tx Frequency", "Bandwidth (kHz)", "Colour Code", "Timeslot", "Contact", "RX Tone", "TX Tone", "Squelch", "Rx Only",
    "NAC", "Step (kHz)", "RAN", "CAN", "NXDN Rate", "YSF Voice", "Contact Type", "Contact ID"];
  const tone = v => v === null || v === undefined || v === 0 ? "None" : typeof v === "number" ? v.toFixed(1) : v;
  function write(cp, table) {
    const N = n => Model.numbers(cp, n);
    if (table === "channel") return text([CHANNELS, ...N("channel").map(n => {
      const c = cp.channel[n], o = c.own ?? {}, fm = Model.isFm(c.mode), p = Model.byNumber(c.mode) && cp.contact[c.contact], is = (...m) => m.includes(c.mode);
      return [n, c.name, TYPE[c.mode] ?? c.mode, mhz(c.rx_hz), mhz(c.tx_hz || c.rx_hz), fm ? (is("fm") ? "25" : "12.5") : "", is("dmr") ? o.colour ?? "" : "", is("dmr") ? o.slot || "" : "", fm ? "" : p ? p.name || "None" : "None",
        fm ? tone(c.rx_tone) : "", fm ? tone(c.tx_tone) : "", fm ? c.squelch ?? "" : "", c.flags.includes("rx_only") ? "Yes" : "No", is("p25") && o.nac !== null ? hex3(o.nac) : "", c.step === "default" ? "" : c.step,
        is("nxdn48", "nxdn96") ? o.ran ?? "" : "", is("m17") ? o.can ?? "" : "", is("nxdn48") ? "48" : is("nxdn96") ? "96" : "", is("ysf") ? {narrow: "DN", wide: "VW"}[o.width] ?? "" : "", p ? KIND[p.kind] ?? "" : "", p && p.kind !== "all" ? p.number : ""];
    })]);
    if (table === "contact") return text([["Contact Name", "ID", "ID Type", "TS Override", "Modes"], ...N("contact").filter(n => KIND[cp.contact[n].kind]).map(n => { const p = cp.contact[n]; return [p.name, p.kind === "all" ? 16777215 : p.number, KIND[p.kind], "Disabled", p.modes.join(" ")]; })]);
    const same = new Map(), most = Math.max(1, ...N("zone").map(n => cp.zone[n].channels.length));
    for (const n of N("channel")) same.set(cp.channel[n].name, (same.get(cp.channel[n].name) ?? 0) + 1);
    const label = n => { const name = cp.channel[n].name; return !name || name[0] === "#" || same.get(name) > 1 ? "#" + n : name; };      // a name that says it alone, or the number
    return text([["Zone Name", ...Array.from({length: most}, (_, i) => `Channel${i + 1}`)], ...N("zone").map(n => { const l = cp.zone[n].channels.filter(c => cp.channel[c]).map(label); return [cp.zone[n].name, ...l, ...Array(most - l.length).fill("")]; })]);
  }

  /* ---- in ---- */
  function tableOf(head) {
    const h = head.map(norm);
    return h.includes("duplex") && h.includes("frequency") ? "chirp" : h.includes("rxfrequency") ? "channel" : h[0] === "zonename" ? "zone" : h[0] === "contactname" && h.includes("id") ? "contact" : null;
  }
  const none = s => /^(|none|off|无)$/i.test(s), bad = (name, v) => { throw new Error(`${name}: ${v}`); };
  const int = (name, v, lo, hi) => /^\d+$/.test(v) && +v >= lo && +v <= hi ? +v : bad(name, v);
  const hz = (name, v) => { const x = /^\d{1,3}([.,]\d*)?$/.test(v) ? Math.round(parseFloat(v.replace(",", ".")) * 1e6) : 0; return x >= 108e6 && x <= 660e6 ? x : bad(name, v); };
  function toneOf(name, v) {
    const s = v.toUpperCase().replace(/\s|HZ$/g, "").replace(",", ".");
    if (none(s)) return null;
    if (/^D[0-7]{3}[NI]?$/.test(s)) return s.length === 4 ? s + "N" : s;
    return Number(s) >= 50 && Number(s) <= 300 ? Math.round(Number(s) * 10) / 10 : bad(name, v);
  }
  const yes = (name, v) => /^(yes|y|true|on|1|是)$/i.test(v) || !/^(|no|n|false|off|0|否)$/i.test(v) && bad(name, v);
  const kindOf = (name, v) => ({group: "group", groupcall: "group", private: "private", privatecall: "private", allcall: "all", all: "all"})[norm(v)] ?? bad(name, v);
  function modeOf(v, width, rate) {
    const m = norm(v), wide = width.replace(",", ".") === "25";
    return {analogue: wide ? "fm" : "nfm", analog: wide ? "fm" : "nfm", nfm: "nfm", fm: width ? wide ? "fm" : "nfm" : "fm", digital: "dmr", dmr: "dmr", p25: "p25", ysf: "ysf", c4fm: "ysf", nxdn: rate === "96" ? "nxdn96" : "nxdn48", nxdn48: "nxdn48", nxdn96: "nxdn96", dstar: "dstar", m17: "m17", am: "am", usb: "usb", lsb: "lsb"}[m] ?? bad("Channel Type", v);
  }
  /* What a row says of a channel: {n, set: fields, own: fields of its mode, contact: [kind, number, name]} */
  function channel(cell, has) {
    const mode = modeOf(cell("Channel Type"), cell("Bandwidth (kHz)"), cell("NXDN Rate")), set = {mode, name: cut(cell("Channel Name"), 24), rx_hz: hz("Rx Frequency", cell("Rx Frequency"))}, own = {};
    const tx = cell("Tx Frequency"); set.tx_hz = !tx || Number(tx) === 0 ? set.rx_hz : Math.round(parseFloat(tx.replace(",", ".")) * 1e6) || bad("Tx Frequency", tx);
    if (has("Rx Only")) set.only = yes("Rx Only", cell("Rx Only"));
    const step = cell("Step (kHz)").replace(",", "."); if (has("Step (kHz)")) set.step = Model.STEPS.includes(Number(step)) ? String(Number(step)) : "default";
    if (Model.isFm(mode)) {
      if (has("RX Tone")) set.rx_tone = toneOf("RX Tone", cell("RX Tone")); if (has("TX Tone")) set.tx_tone = toneOf("TX Tone", cell("TX Tone"));
      const s = cell("Squelch"); if (has("Squelch")) set.squelch = /^\d$/.test(s) ? +s : /^\d+%$/.test(s) ? Math.min(9, Math.round(parseInt(s) * .09)) : norm(s) === "open" ? 0 : norm(s) === "closed" ? 9 : null;
    }
    const num = (k, name, lo, hi) => { const v = cell(name); if (has(name)) own[k] = none(v) ? null : int(name, v, lo, hi); };
    if (mode === "dmr") { num("colour", "Colour Code", 0, 15); if (has("Timeslot")) { const s = cell("Timeslot"); own.slot = none(s) ? 0 : int("Timeslot", s.replace(/^ts/i, ""), 0, 2); } }
    if (mode === "p25" && has("NAC")) { const v = cell("NAC"); own.nac = none(v) ? null : /^[0-9a-f]{1,3}$/i.test(v) ? parseInt(v, 16) : bad("NAC", v); }
    if (mode === "nxdn48" || mode === "nxdn96") num("ran", "RAN", 0, 63);
    if (mode === "m17") num("can", "CAN", 0, 15);
    if (mode === "ysf" && has("YSF Voice")) own.width = {dn: "narrow", vw: "wide"}[norm(cell("YSF Voice"))] ?? "default";
    const out = {n: has("Channel Number") ? int("Channel Number", cell("Channel Number"), 0, 1e6) : 0, set, own};
    if (Model.byNumber(mode) && has("Contact")) { const type = cell("Contact Type"), number = cell("Contact ID"), name = cell("Contact"); out.contact = type ? [kindOf("Contact Type", type), number ? int("Contact ID", number, 1, 16777215) : 0, none(name) ? "" : name] : none(name) ? [] : ["", 0, name]; }
    return out;
  }
  function chirp(cell) {
    const f = hz("Frequency", cell("Frequency")), offset = Math.round(parseFloat(cell("Offset") || "0") * 1e6), way = cell("Duplex").toLowerCase(), mode = {fm: "fm", nfm: "nfm", dmr: "dmr", p25: "p25", dv: "dstar", dn: "ysf", am: "am", nam: "am", usb: "usb", lsb: "lsb"}[norm(cell("Mode"))] ?? bad("Mode", cell("Mode"));
    const set = {mode, name: cut(cell("Name"), 24), rx_hz: f, tx_hz: way === "+" ? f + offset : way === "-" ? f - offset : way === "split" ? offset : f, only: way === "off", rx_tone: null, tx_tone: null}, how = norm(cell("Tone")), code = v => "D" + v.padStart(3, "0"), pole = cell("DtcsPolarity") || "NN";
    const step = Number(cell("TStep")); set.step = Model.stepFor(mode, Model.STEPS.includes(step) ? String(step) : "default");
    if (how === "tone") set.tx_tone = toneOf("rToneFreq", cell("rToneFreq")); else if (how === "tsql") set.tx_tone = set.rx_tone = toneOf("cToneFreq", cell("cToneFreq"));
    else if (how === "dtcs") { set.tx_tone = code(cell("DtcsCode")) + (pole[0] === "R" ? "I" : "N"); set.rx_tone = code(cell("DtcsCode")) + (pole[1] === "R" ? "I" : "N"); } else if (how) bad("Tone", cell("Tone"));
    return {n: int("Location", cell("Location"), 0, 1e6), set, own: {}};
  }
  /* A file: {table, list, wrong: [[row, what], ...]}; throws "notCsv" */
  function read(bytes) {
    const all = rows(bytes), top = all.findIndex(r => r.some(c => c)), table = top < 0 ? null : tableOf(all[top]);
    if (!table) throw new Error("notCsv");
    const at = new Map(all[top].map((h, i) => [norm(h), i])), list = [], wrong = [];
    all.slice(top + 1).forEach((r, i) => {
      if (!r.some(c => c)) return;
      const has = name => at.has(norm(name)), cell = name => r[at.get(norm(name))] ?? "";
      try {
        if (table === "zone") list.push({name: cut(r[0] || bad("Zone Name", ""), 24), channels: r.slice(1).filter(c => c && !none(c))});
        else if (table === "contact") { const kind = kindOf("ID Type", cell("ID Type") || "group"), modes = cell("Modes").toLowerCase().split(/[ ,/]+/).filter(m => Model.MODES.includes(m)); list.push({kind, number: kind === "all" ? 0 : int("ID", cell("ID"), 1, 16777215), name: cut(cell("Contact Name"), 24), modes}); }
        else list.push(table === "chirp" ? chirp(cell) : channel(cell, has));
      } catch (e) { wrong.push([top + i + 2, e.message]); }
    });
    if (table === "chirp" && list.some(c => !c.n)) for (const c of list) c.n++;      // its first one may be 0
    return {table: table === "chirp" ? "channel" : table, list, wrong};
  }

  /* All that was read into a copy of cp: added, or in place of what is there. {cp, done: {channel, zone, contact}, missing: what did not fit or was not found} */
  function apply(cp, files, replace) {
    cp = Model.copy(cp);
    const of = t => files.filter(f => f.table === t).flatMap(f => f.list), done = {}, missing = [], places = new Map(), fresh = new Set();
    const contact = (kind, number, name) => Model.numbers(cp, "contact").find(n => { const p = cp.contact[n]; return kind ? p.kind === kind && (kind === "all" || p.number === number) : p.name === name; }) ?? 0;
    const store = (t, n, r) => { if (!n) { missing.push(r.name || t); return 0; } cp[t][n] = r; done[t] = (done[t] ?? 0) + 1; return n; };
    if (files.some(f => f.table === "contact")) {           // the same number stays the same contact: the channels keep calling it
      const kept = new Set();
      for (const p of of("contact")) { const n = contact(p.kind, p.number); kept.add(store("contact", n || Model.free(cp, "contact"), Model.clean("contact", {...cp.contact[n], ...p}))); }
      if (replace) Model.remove(cp, "contact", Model.numbers(cp, "contact").filter(n => !kept.has(n)));
    }
    if (files.some(f => f.table === "channel")) {
      const was = cp.channel, list = of("channel"), most = CP.table("channel").count;
      if (replace) cp.channel = [];
      for (const c of list) {
        const n = replace && c.n >= 1 && c.n <= most && !cp.channel[c.n] ? c.n : Model.free(cp, "channel"), old = replace && n === c.n && was[n]?.mode === c.set.mode ? was[n] : Model.newChannel({mode: c.set.mode}), {only, ...set} = c.set;
        const flags = only === undefined ? old.flags : [...old.flags.filter(f => f !== "rx_only"), ...(only ? ["rx_only"] : [])], r = {...old, ...set, flags, own: {...old.own, ...c.own}};
        if (c.contact) {
          const [kind, number, name] = c.contact;
          r.contact = c.contact.length ? contact(kind, number, name) : 0;
          if (c.contact.length && !r.contact && kind && (number || kind === "all")) r.contact = store("contact", Model.free(cp, "contact"), Model.newContact({kind, number, name: cut(name, 24)}));
          else if (c.contact.length && !r.contact) missing.push(name);
        }
        if (store("channel", n, Model.clean("channel", r))) { fresh.add(n); if (!places.has(c.n)) places.set(c.n, n); }
      }
      if (replace) Model.remove(cp, "channel", Object.keys(was).map(Number).filter(n => !cp.channel[n]));
    }
    if (files.some(f => f.table === "zone")) {
      if (replace) cp.zone = [];
      const names = new Map();
      for (const n of [...Model.numbers(cp, "channel")].sort((a, b) => fresh.has(b) - fresh.has(a) || a - b)) if (!names.has(cp.channel[n].name)) names.set(cp.channel[n].name, n);
      for (const z of of("zone")) {
        const channels = z.channels.map(s => { const k = /^#(\d+)$/.exec(s), n = k ? places.get(+k[1]) ?? (cp.channel[k[1]] ? +k[1] : 0) : names.get(cut(s, 24)); if (!n) missing.push(s); return n; }).filter(n => n).slice(0, 96), n = Model.numbers(cp, "zone").find(n => cp.zone[n].name === z.name);
        store("zone", n || Model.free(cp, "zone"), Model.newZone({...cp.zone[n], name: z.name, channels}));
      }
    }
    return {cp, done, missing};
  }
  return {write, read, apply};
})();
