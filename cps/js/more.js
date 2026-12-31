/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The pages for APRS, the broadcast stations and the satellites. */

/* ---- a place: the radio has it in 1/100000 degree, latitude and longitude, 4 bytes each; here it is a locator (src/ui/gps.c) ---- */
const Place = {
  locator(raw) {
    if (raw?.length !== 8) return "";
    const d = new DataView(Uint8Array.from(raw).buffer), a = (d.getInt32(4, true) + 18000000) % 36000000, b = Math.min(d.getInt32(0, true) + 9000000, 17999999), c = (from, n) => String.fromCharCode(from.charCodeAt(0) + Math.floor(n));
    return c("A", a / 2e6) + c("A", b / 1e6) + c("0", a / 2e5 % 10) + c("0", b / 1e5 % 10) + c("a", a % 2e5 * 24 / 2e5) + c("a", b % 1e5 * 24 / 1e5);
  },
  raw(s) {                                                  // null: no locator
    if (!/^[A-R]{2}\d\d([A-X]{2})?$/i.test(s)) return null;
    const v = [...s.toUpperCase()].map((c, i) => c.charCodeAt(0) - (i >> 1 === 1 ? 48 : 65)), whole = s.length === 6, [e, f] = whole ? v.slice(4) : [12, 12], d = new DataView(new ArrayBuffer(8));
    d.setInt32(4, v[0] * 2e6 + v[2] * 2e5 + Math.floor(e * 2e5 / 24) + (whole ? 4166 : 0) - 18000000, true); d.setInt32(0, v[1] * 1e6 + v[3] * 1e5 + Math.floor(f * 1e5 / 24) + (whole ? 2083 : 0) - 9000000, true);
    return [...new Uint8Array(d.buffer)];
  },
};

function aprsPage(main) {
  const cp = App.cp, a = cp.aprs[1] ?? {}, own = cp.settings.station || 1, me = cp.station[own];
  const put = (table, n) => k => v => { cp[table][n] = Model.clean(table, {...cp[table][n], [k]: v}); if (Model.same(table, cp[table][n], null)) delete cp[table][n]; App.changed(); }, set = put("aprs", 1);
  const line = (label, control) => { control.setAttribute("aria-label", label); return el("div", {class: "set-row"}, el("label", {}, label), el("div", {class: "set-control"}, control)); };
  const symbols = [["/[", "symWalker"], ["/>", "symCar"], ["/k", "symTruck"], ["/b", "symBike"], ["/s", "symBoat"], ["/-", "symHouse"], ["/;", "symTent"], ["/r", "symRadio"]].map(([v, k]) => [v, `${t(k)}  ${v}`]), each = [[0, t("aprsByHand")], ...[120, 300, 600, 1800].map(s => [s, t("minutes", s / 60)])];
  if (a.symbol && !symbols.some(s => s[0] === a.symbol)) symbols.push([a.symbol, a.symbol]);
  if (a.interval_s && !each.some(s => s[0] === a.interval_s)) each.push([a.interval_s, t("seconds", a.interval_s)]);
  main.append(titled("aprs"), el("div", {class: "card settings"},
    line(t("aprsMhz"), input(a.hz || 144390000, set("hz"), parseMhz(108e6, 660e6), mhz, {inputMode: "decimal"})),
    line("SSID", select(range(1, 15).map(v => [v, `${me?.call || "N0CALL"}-${v}`]), me?.ssid || 7, v => put("station", own)("ssid")(Number(v)))),
    line(t("aprsSymbol"), select(symbols, a.symbol || "/[", set("symbol"))),
    line(t("aprsPath"), input(a.path || "WIDE1-1,WIDE2-1", set("path"), v => { v = v.toUpperCase().replace(/\s/g, ""); return v.length <= 24 && /^([A-Z0-9]{1,6}(-\d{1,2})?(,|$)){0,3}$/.test(v) && !v.endsWith(",") ? v : null; })),
    line(t("aprsEach"), select(each, a.interval_s ?? 0, v => set("interval_s")(Number(v)))),
    line(t("place"), input(Place.locator(cp.settings.place), v => { if (v.length) cp.settings.place = v; else delete cp.settings.place; App.changed(); }, v => v === "" ? [] : Place.raw(v), v => typeof v === "string" ? v : Place.locator(v), {placeholder: "AA00aa"}))), el("p", {class: "note"}, t("aprsText")));
}

/* ---- the stations of the broadcast radio ---- */
const broadcastShown = o => o.band !== "fm" ? `${o.hz / 1000} kHz` : `${+(o.hz / 1e6).toFixed(2)} MHz`;
function parseBroadcast(s) {                                // "98.1": MHz; "1010": kHz
  const v = /^\d+([.,]\d+)?/.test(s) && /^[\d.,]+\s*([mk]hz)?$/i.test(s) ? parseFloat(s.replace(",", ".")) : NaN;
  return v >= 64 && v <= 108 && !/k/i.test(s) ? {band: "fm", hz: Math.round(v * 100) * 10000} : v >= 153 && v <= 30000 && !/m/i.test(s) ? {band: "am", hz: Math.round(v * 1000)} : null;
}
/* As it is stored: another frequency keeps the sideband, AM only whole kHz. */
const broadcastMade = (o, x) => { const n = {...o, ...x}; if (x.hz && !x.keep && x.band === "am" && ["usb", "lsb"].includes(o?.band)) n.band = o.band; if (n.band === "am") n.hz = Math.round(n.hz / 1000) * 1000; return n; };
/* The patch with which the radio's broadcast receiver hears sidebands: rows of 8 bytes, commands 0x15 and 0x16, the last with its number. It is not part of this software. */
function patchFile(b) {
  const n = b.length;
  if (n < 64 || n > 32768 || n % 8 || b[0] !== 0x15) return null;
  for (let i = 0; i < n; i += 8) if (b[i] !== 0x15 && b[i] !== 0x16) return null;
  if (b[n - 8] !== 0x15 || b.subarray(n - 7, n - 2).some(x => x)) return null;
  return [...b.subarray(n - 2)].map(x => x.toString(16).padStart(2, "0")).join("").toUpperCase();
}
const PATCH_AT = "https://github.com/pu2clr/SI4735/blob/master/src/patch_init.h";
/* The same rows as C source, the way they are published: the numbers outside the comments. */
const patchBytes = b => b[0] === 0x15 ? b : new Uint8Array([...new TextDecoder().decode(b).replace(/\/\*[^]*?\*\/|\/\/.*/g, "").matchAll(/\b0x([0-9a-f]{1,2})\b/gi)].map(m => parseInt(m[1], 16)));
async function openPatch([f]) {
  const b = patchBytes(new Uint8Array(await f.arrayBuffer())), name = patchFile(b);
  if (!name) { toast(t("badFile", t("patchBad")), 8000); return; }
  await writeFiles(() => [...onRadio().filter(x => x.kind === "SSB" && x.name !== name).map(x => ({kind: "SSB", name: x.name, data: null})), {kind: "SSB", name, data: b}]);
}
function broadcastPage(main) {
  const cp = App.cp, body = el("tbody"), named = (label, control) => { control.setAttribute("aria-label", label); return el("td", {}, control); };
  const put = (n, o) => { cp.broadcast[n] = Model.clean("broadcast", broadcastMade(cp.broadcast[n], o)); App.changed(); };
  const add = button(t("add"), "plus", () => { const n = Model.free(cp, "broadcast"); if (!n) { toast(t("full")); return; } put(n, {name: "", band: "fm", hz: 98100000}); App.render(); document.querySelector("main tbody tr:last-child input")?.focus(); });
  for (const n of Model.numbers(cp, "broadcast")) {
    const o = cp.broadcast[n];
    if (o.band === "empty") continue;
    body.append(el("tr", {}, el("td", {class: "num"}, n), named(t("broadcastAt"), input(o, v => put(n, v), parseBroadcast, broadcastShown)), named(t("mode"), o.band === "fm" ? el("span", {}, "FM") : select([["am", "AM"], ["lsb", "LSB"], ["usb", "USB"]], o.band, band => { put(n, {band}); App.render(); })), named(t("name"), nameInput(o.name ?? "", v => put(n, {name: v}))),
      el("td", {}, iconButton("trash", t("delete"), () => { delete cp.broadcast[n]; App.changed(); App.render(); }, "danger"))));
  }
  const files = onRadio(), there = files?.find(f => f.kind === "SSB");
  main.append(titled("broadcast", add), el("p", {class: "note"}, t("broadcastText")),
    body.children.length ? el("div", {class: "card scroll"}, el("table", {class: "grid form"}, el("thead", {}, el("tr", {}, [t("number"), t("broadcastAt"), t("mode"), t("name"), ""].map(h => el("th", {}, h)))), body)) : el("div", {class: "card"}, el("div", {class: "empty"}, t("noneYet"))),
    cardOf(t("patch"), paragraph(t("patchText")), el("p", {}, el("a", {href: PATCH_AT, target: "_blank", rel: "noopener noreferrer"}, t("patchGet"))), paragraph(!files ? t("connectFirst") : there ? t("patchThere", there.name, dateOf(there.stamp)) : t("patchNone")),
      files ? el("div", {class: "choices"}, opener(t("patchOpen"), ".h,.bin", openPatch), there ? button(t("satsRemove"), "trash", () => writeFiles(() => [{kind: "SSB", name: there.name, data: null}]), "danger") : null) : null));
}

/* ---- the satellites: their file for the radio (src/services/orbit.h), the same as tools/sats.py makes ---- */
const Sats = (() => {
  const TURN = 2 * Math.PI, rad = d => d * Math.PI / 180, MOST = 32;
  function elements(l1, l2) {                               // {epoch, f: what struct sat has between the epoch and the frequencies}
    const year = Number(l1.slice(18, 20)), epoch = Date.UTC(year + (year < 57 ? 2000 : 1900), 0, 1) / 1000 + (Number(l1.slice(20, 32)) - 1) * 86400, slower = Number(l1.slice(33, 43)) * TURN;
    const [i, node, e, w, m] = [rad(Number(l2.slice(8, 16))), rad(Number(l2.slice(17, 25))), Number("0." + l2.slice(26, 33).trim()), rad(Number(l2.slice(34, 42))), rad(Number(l2.slice(43, 51)))];
    const n = Number(l2.slice(52, 63)) * TURN, a = Math.cbrt(398600.4418 / (n / 86400) ** 2), b = a * Math.sqrt(1 - e * e), p = 1.5 * 1.08263e-3 * (6378.137 * a / b / b) ** 2 * n;
    const aries = rad((280.46061837 + 360.98564736629 * (epoch / 86400 + 2440587.5 - 2451545)) % 360);
    return {epoch, f: [epoch % 1, Math.sin(i), Math.cos(i), node, e, w, m, n, a, b, -p * Math.cos(i), p * (5 * Math.cos(i) ** 2 - 1) / 2, -2 * slower / n / 3, aries]};
  }
  function orbits(text) {                                   // {catalog number: elements}; throws
    const l = text.split(/\r?\n/).map(s => s.trimEnd()), out = {}, right = s => s.length >= 69 && [...s.slice(0, 68)].reduce((n, c) => n + (c === "-" ? 1 : /\d/.test(c) ? Number(c) : 0), 0) % 10 === Number(s[68]);
    for (let k = 0; k + 1 < l.length; k++) if (l[k].startsWith("1 ") && l[k + 1].startsWith("2 ") && l[k].slice(2, 7) === l[k + 1].slice(2, 7) && right(l[k]) && right(l[k + 1])) out[Number(l[k].slice(2, 7))] = elements(l[k], l[k + 1]);
    if (!Object.keys(out).length) throw new Error(t("notOrbits"));
    return out;
  }
  function file(have, now) {
    const list = CP_SATELLITES.filter(s => have[s.catalog]).slice(0, MOST), b = new Uint8Array(16 + 112 * list.length), d = new DataView(b.buffer), utf8 = new TextEncoder();
    b.set(utf8.encode("BT9S")); b[4] = 1; b[5] = list.length; d.setUint16(6, 112, true); d.setUint32(8, now, true);
    list.forEach((s, i) => {
      let at = 16 + 112 * i;
      const o = have[s.catalog];
      b.set(utf8.encode(s.name).subarray(0, 11), at); d.setUint32(at + 12, Math.floor(o.epoch), true);
      o.f.forEach((v, k) => d.setFloat32(at + 16 + 4 * k, v, true));
      ["voice", "aprs", "other"].forEach((k, w) => { const [down = 0, up = 0, tone = 0, arm = 0] = s[k] ?? []; at = 16 + 112 * i + 72 + 12 * w; d.setUint32(at, down, true); d.setUint32(at + 4, up, true); d.setUint16(at + 8, tone, true); d.setUint16(at + 10, arm, true); });
    });
    return b;
  }
  return {orbits, file, have: null, name: ""};
})();
async function openOrbits(files) {
  try { Sats.have = Sats.orbits(await files[0].text()); Sats.name = files[0].name; toast(t("opened", files[0].name)); } catch (e) { toast(t("badFile", why(e)), 8000); }
  App.render();
}
function satsPage(main) {
  const files = onRadio(), there = files?.find(f => f.kind === "SATS"), have = Sats.have, days = o => Math.max(0, Math.round((Date.now() / 1000 - o.epoch) / 86400));
  const f = hz => hz ? +(hz / 1e6).toFixed(4) + "" : "—", way = w => w ? `${f(w[0])} / ${f(w[1])}` + (w[2] ? ` · ${w[2] / 10}` : "") : "";
  const go = button(t("satsWrite"), "upload", () => writeFiles(() => [{kind: "SATS", name: there?.name ?? "amateur", data: Sats.file(have, Math.floor(Date.now() / 1000))}]), "primary"); go.disabled = !files || !have;
  main.append(titled("sats", go), el("div", {class: "boxes"},
    cardOf(t("satsOnRadio"), paragraph(!files ? t("connectFirst") : there ? t("satsThere", dateOf(there.stamp)) : t("satsNone")), there ? button(t("satsRemove"), "trash", () => writeFiles(() => [{kind: "SATS", name: there.name, data: null}]), "danger") : null),
    cardOf(t("satsOrbits"), paragraph(t("satsGet"), " ", el("a", {href: "https://celestrak.org/NORAD/elements/gp.php?GROUP=amateur&FORMAT=tle", target: "_blank", rel: "noopener"}, "amateur.txt")), have ? el("p", {class: "line"}, Sats.name) : null, opener(t("satsOpen"), ".txt,.tle,.php", openOrbits)),
    el("p", {class: "note"}, t("satsText")),
    el("div", {class: "card scroll"}, el("table", {class: "grid"}, el("thead", {}, el("tr", {}, [t("name"), t("satsVoice"), "APRS", t("satsOther"), t("satsAge")].map(h => el("th", {}, h)))),
      el("tbody", {}, CP_SATELLITES.map(s => el("tr", {}, el("td", {class: "name"}, s.name), ["voice", "aprs", "other"].map(k => el("td", {class: "mono"}, way(s[k]))), el("td", {}, !have ? "" : have[s.catalog] ? t("days", days(have[s.catalog])) : t("satsMissing")))))))));
}
PAGES.find(p => p[0] === "radio").push(["aprs", "aprs", aprsPage], ["broadcast", "broadcast", broadcastPage]);
PAGES.find(p => p[0] === "resources").push(["sats", "sats", satsPage]);
