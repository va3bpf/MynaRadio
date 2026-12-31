/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The pages. Only what the firmware does is shown; what else the codeplug has is kept as it is. */
const App = {cp: Model.empty(), base: null, tab: "channel", at: {channel: 0, contact: 0, zone: 0}, filter: {channel: "", contact: "", zone: ""}, ticked: new Set(), changed() {}, render() {}};
const LABEL = {nfm: "NFM", fm: "FM", dmr: "DMR", p25: "P25", ysf: "YSF", nxdn48: "NXDN48", nxdn96: "NXDN96", dstar: "D-STAR", m17: "M17", am: "AM", usb: "USB", lsb: "LSB"};
const hex3 = v => v.toString(16).toUpperCase().padStart(3, "0");
const contactLabel = p => !p ? "?" : p.kind === "all" ? `${p.name || t("all")}` : p.kind === "private" ? `${p.name} · ${p.number}` : `${p.name || "TG"} · TG ${p.number}`;
const titleOf = (table, n) => { const o = App.cp[table][n]; return `${n} ${o?.name ?? o?.call ?? ""}`.trim(); };
const pill = m => el("span", {class: "pill " + m}, LABEL[m] ?? m);
const range = (lo, hi) => Array.from({length: hi - lo + 1}, (_, i) => lo + i);
/* what the firmware takes when a field says nothing: src/codeplug/config.c */
const DEFAULT = {colour: 1, nac: 0x293, ran: 1, can: 0, squelch: 3};

function details(c) {
  const o = c.own, to = Model.byNumber(c.mode) ? (c.contact ? contactLabel(App.cp.contact[c.contact]) : t("none")) : "", v = k => o?.[k] ?? DEFAULT[k];
  const s = Model.isFm(c.mode) ? (c.tx_tone || c.rx_tone ? `${t("toneTx")} ${c.tx_tone ?? t("off")}` + (c.rx_tone === c.tx_tone ? "" : ` / ${c.rx_tone ?? t("off")}`) : "") : c.mode === "dmr" ? `CC${v("colour")} ${o.slot ? "TS" + o.slot : "TS1+2"}` : c.mode === "p25" ? `NAC ${hex3(v("nac"))}` :
    c.mode.startsWith?.("nxdn") ? `RAN ${v("ran")}` : c.mode === "m17" ? `CAN ${v("can")}` : c.mode === "ysf" ? (o.width === "wide" ? "VW" : "DN") : "";
  return [s, to, c.flags.includes("rx_only") ? t("rxOnly") : ""].filter(x => x).join(" · ");
}

/* ---- a table with ticks, a filter and an editor beside it: channels and contacts ---- */
function tablePage(main, o) {                               // {table, title, heads, cells, words, editor, make, sorts, bulk}
  const {table} = o, cp = App.cp, body = el("tbody"), side = el("div", {class: "card drawer"}), all = el("input", {type: "checkbox", title: t("tickAll"), "aria-label": t("tickAll")});
  const numbers = () => Model.numbers(cp, table), shown = () => { const f = App.filter[table]; return numbers().filter(n => !f || o.words(cp[table][n], n).toLowerCase().includes(f)); };
  const del = button(t("delete"), "trash", async () => {
    const list = ticked(), used = new Set(list.flatMap(n => Model.users(cp, table, n)).filter(([k, n]) => k !== table || !list.includes(n)).map(String)).size;
    if (!list.length || !await ask(t("deleteAsk", list.length === 1 ? titleOf(table, list[0]) : list.length), used ? t("deleteUsed", used) : "", t("delete"), "danger")) return;
    Model.remove(cp, table, list);
    App.ticked.clear();
    if (!cp[table][App.at[table]]) App.at[table] = 0;
    App.changed(); draw(true);
  }, "danger");
  const copy = button(t("duplicate"), "copy", () => { let last = 0; for (const n of ticked()) { const k = Model.free(cp, table); if (!k) { toast(t("full")); break; } cp[table][k] = Model.clean(table, cp[table][n]); last = k; } if (last) { App.at[table] = last; App.ticked.clear(); App.changed(); draw(true, true); } });
  const edit = o.bulk && button(t("editTicked"), "settings", async () => { if (await o.bulk(ticked())) { App.changed(); draw(true); } });
  /* what the buttons work on: the ticked ones, else the one that is open */
  const ticked = () => App.ticked.size ? numbers().filter(n => App.ticked.has(n)) : cp[table][App.at[table]] ? [App.at[table]] : [];
  all.addEventListener("change", () => { for (const n of shown()) if (all.checked) App.ticked.add(n); else App.ticked.delete(n); draw(); });

  const rows = new Map();
  function row(n) {
    const c = cp[table][n], tick = el("input", {type: "checkbox", checked: App.ticked.has(n), "aria-label": titleOf(table, n)});
    tick.addEventListener("change", () => { if (tick.checked) App.ticked.add(n); else App.ticked.delete(n); marks(); });
    const tr = el("tr", {class: n === App.at[table] ? "selected" : "", tabIndex: 0, onclick: e => { if (e.target !== tick) open(n); }, onkeydown: e => {
      if (e.target === tr && (e.key === "ArrowDown" || e.key === "ArrowUp")) { const next = e.key === "ArrowDown" ? tr.nextSibling : tr.previousSibling; if (next?.focus) { next.focus(); next.click(); } e.preventDefault(); } }},
    el("td", {class: "tick"}, tick), el("td", {class: "num"}, n), o.cells(c, n));
    rows.set(n, tr);
    return tr;
  }
  function marks() {
    const list = shown(), k = list.filter(n => App.ticked.has(n)).length, some = ticked().length;
    all.checked = !!list.length && k === list.length; all.indeterminate = k > 0 && k < list.length;
    for (const [b, key] of [[del, "delete"], [copy, "duplicate"], [edit, "editTicked"]]) if (b) { b.disabled = !some; b.lastChild.textContent = t(key) + (App.ticked.size ? ` (${App.ticked.size})` : ""); }
  }
  function open(n) { rows.get(App.at[table])?.classList.remove("selected"); App.at[table] = n; rows.get(n)?.classList.add("selected"); marks(); editor(); }
  function editor() {
    const n = App.at[table], c = cp[table][n];
    if (!c) { side.replaceChildren(el("div", {class: "empty"}, t(numbers().length ? "pickOne" : "noneYet"))); return; }
    o.editor(side, c, n, () => { App.changed(); const old = rows.get(n), tr = row(n); old?.replaceWith(tr); }, editor);
  }
  function draw(more = false, seek = false) {
    rows.clear();
    const list = shown();
    body.replaceChildren(...list.map(row));
    if (!list.length) body.append(el("tr", {class: "none"}, el("td", {colSpan: o.heads.length + 2, class: "empty"}, t("noneYet"))));
    marks();
    if (more) editor();
    if (seek) rows.get(App.at[table])?.scrollIntoView({block: "center"});
  }
  main.append(el("div", {class: "page-head"}, el("h2", {}, o.title), el("div", {class: "spacer"}), searchBox(App.filter[table], f => { App.filter[table] = f; draw(); }), edit, copy, del,
    button(t("sort"), "down", async () => {
      let done = false;
      const pick = order => { const to = Model.reorder(cp, table, order, true); App.at[table] = to.get(App.at[table]) ?? 0; App.ticked.clear(); done = true; document.querySelector("dialog").close(); };
      await dialog(t("sort").replace("…", ""), el("div", {}, el("p", {class: "text"}, t("sortText")), el("div", {class: "choices"},
        o.sorts.map(([key, by]) => button(t(key), null, () => pick(by ? numbers().sort((a, b) => by(cp[table][a], cp[table][b]) || a - b) : numbers()))))), [[t("cancel"), null, "ghost"]]);
      if (done) { App.changed(); draw(true, true); }
    }),
    button(t("add"), "plus", () => { const n = Model.free(cp, table); if (!n) { toast(t("full")); return; } cp[table][n] = o.make(n); App.at[table] = n; App.filter[table] = ""; App.changed(); App.render(); }, "primary")),
  el("div", {class: "work"}, el("div", {class: "card grow"}, el("div", {class: "table-wrap"}, el("table", {class: "grid"}, el("thead", {}, el("tr", {}, el("th", {class: "tick"}, all), el("th", {}, t("number")), o.heads.map(h => el("th", {}, h)))), body))), side));
  draw(true, true);
}
const section = (title, ...fields) => el("div", {class: "section"}, title ? el("h4", {}, title) : null, el("div", {class: "fields"}, fields));

/* ---- channels ---- */
const dflt = (v, show = x => x) => [null, t("dflt", show(v))];
const tones = now => [[null, t("off")], ...Model.CTCSS.map(x => [x, x.toFixed(1)]), ...(now && !Model.CTCSS.includes(now) ? [[now, String(now)]] : [])];
const contactsFor = (mode, now) => [[0, t("none")], ...Model.numbers(App.cp, "contact").filter(n => n === now || Model.fits(App.cp.contact[n], mode)).map(n => [n, contactLabel(App.cp.contact[n])]), ...(now && !App.cp.contact[now] ? [[now, "? " + now]] : [])];
const squelches = () => [dflt(3), [0, t("squelchOpen")], ...range(1, 9).map(v => [v, v])];
const steps = () => [["default", t("dflt", "12.5 kHz")], ...Model.STEPS.map(s => [String(s), s < 1 ? s * 1000 + " Hz" : s + " kHz"])];
/* What one field of a channel can be: [label, control(value, set), for which modes]; the editor and the change of many use it */
const OWN_FIELDS = {
  colour: ["colour", ["dmr"], () => [dflt(1), ...range(0, 15).map(v => [v, v])]], slot: ["slot", ["dmr"], () => [[0, t("slotBoth")], [1, "TS1"], [2, "TS2"]]], ran: ["ran", ["nxdn48", "nxdn96"], () => [dflt(1), ...range(0, 63).map(v => [v, v])]],
  can: ["can", ["m17"], () => [dflt(0), ...range(0, 15).map(v => [v, v])]], width: ["ysfVoice", ["ysf"], () => [["default", t("dflt", "DN")], ["narrow", t("ysfNarrow")], ["wide", t("ysfWide")]]],
};
function channelEditor(side, c, n, changed, again) {
  const set = k => v => { c[k] = v; changed(); }, own = k => v => { c.own[k] = v; changed(); };
  const flag = k => v => { c.flags = c.flags.filter(f => f !== k); if (v) c.flags.push(k); changed(); };
  const tx = c.tx_hz || c.rx_hz;
  const kinds = Object.entries(OWN_FIELDS).filter(([, [, modes]]) => modes.includes(c.mode)).map(([k, [label, , list]]) => field(t(label), select(list(), c.own[k], own(k))));
  side.replaceChildren(el("div", {class: "drawer-head"}, el("h3", {}, t("channelN", n)), pill(c.mode)),
    section("", field(t("name"), nameInput(c.name, set("name")), true),
      field(t("mode"), select(Model.MODES.map(m => [m, LABEL[m]]), c.mode, m => { const kept = Model.byNumber(m) && c.contact && Model.fits(App.cp.contact[c.contact] ?? {}, m) ? c.contact : 0; Object.assign(c, Model.clean("channel", {...c, mode: m, step: Model.stepFor(m, c.step), contact: kept, own: undefined})); changed(); again(); })),
      check(t("rxOnly"), c.flags.includes("rx_only"), flag("rx_only")),
      field(t("rx") + " MHz", input(c.rx_hz, v => { const to = tx + v - c.rx_hz; c.tx_hz = Model.sends(tx) && !Model.sends(to) ? v : to; c.rx_hz = v; changed(); again(); }, parseMhz(108e6, 660e6), mhz, {inputMode: "decimal", title: t("txFollows")})),
      field(t("tx") + " MHz", input(tx, v => { c.tx_hz = v; changed(); again(); }, parseMhz(1e6, 999e6), mhz, {inputMode: "decimal"})),
      Model.sends(tx) || c.flags.includes("rx_only") ? null : el("p", {class: "hint"}, t("noTxHere", mhz(tx)))),
    section(LABEL[c.mode] ?? "", kinds,
      c.mode === "p25" ? field(t("nac"), input(c.own.nac ?? DEFAULT.nac, own("nac"), s => /^[0-9a-f]{1,3}$/i.test(s) ? parseInt(s, 16) : null, hex3)) : null,
      Model.byNumber(c.mode) ? field(t("callTo"), select(contactsFor(c.mode, c.contact), c.contact, set("contact")), true) : null,
      Model.isFm(c.mode) ? [field(t("toneTx"), select(tones(c.tx_tone), c.tx_tone, set("tx_tone"))), field(t("toneRx"), select(tones(c.rx_tone), c.rx_tone, set("rx_tone"))), field(t("squelch"), select(squelches(), c.squelch, set("squelch")))] : null,
      field(t("step"), select(steps(), c.step, set("step")))));
}
async function bulkEdit(list) {
  const cp = App.cp, zones = Model.numbers(cp, "zone").map(n => [n, cp.zone[n].name]);
  const what = [["contact", t("callTo"), () => [[0, t("none")], ...Model.numbers(cp, "contact").map(n => [n, contactLabel(cp.contact[n])])], Model.byNumber],
    ...Object.entries(OWN_FIELDS).map(([k, [label, modes, options]]) => ["own." + k, t(label), options, m => modes.includes(m)]),
    ["tx_tone", t("toneTx"), () => tones(), Model.isFm], ["rx_tone", t("toneRx"), () => tones(), Model.isFm], ["squelch", t("squelch"), squelches, Model.isFm], ["step", t("step"), steps, () => true],
    ["rx_only", t("rxOnly"), () => [[true, t("on")], [false, t("off")]], () => true], ...(zones.length ? [["zone", t("addToZone"), () => zones, () => true]] : [])]
    .filter(([, , , fit]) => list.some(n => fit(cp.channel[n].mode)));
  let item = what[0], value, box = el("div", {class: "field"});
  const values = () => { const o = item[2](); value = o[0][0]; box.replaceChildren(el("label", {}, t("to")), select(o, value, v => { value = v; })); };
  values();
  const go = await dialog(`${t("editTicked").replace("…", "")} (${list.length})`, el("div", {class: "fields"}, field(t("what"), select(what.map((w, i) => [i, w[1]]), 0, i => { item = what[i]; values(); })), box), [[t("cancel"), null, "ghost"], [t("apply"), true, "primary"]]);
  if (!go) return false;
  let done = 0;
  for (const n of list) {
    const c = cp.channel[n], k = item[0];
    if (!item[3](c.mode) || k === "contact" && value && !Model.fits(cp.contact[value], c.mode)) continue;
    if (k === "rx_only") c.flags = [...c.flags.filter(f => f !== k), ...(value ? [k] : [])];
    else if (k === "zone") { const l = cp.zone[value].channels; if (!l.includes(n)) { if (l.length >= 96) { toast(t("zoneFull")); break; } l.push(n); } }
    else if (k.startsWith("own.")) c.own[k.slice(4)] = value; else c[k] = value;
    done++;
  }
  toast(t("applied", done, list.length - done));
  return true;
}
const byText = (a, b) => a.name.localeCompare(b.name, undefined, {numeric: true});
function channelPage(main) {
  tablePage(main, {table: "channel", title: t("channels"), heads: [t("name"), t("mode"), t("rx") + " MHz", t("tx") + " MHz", t("params")],
    cells: c => [el("td", {class: "name"}, c.name), el("td", {}, pill(c.mode)), el("td", {class: "mono"}, mhz(c.rx_hz)), el("td", {class: "mono" + ((c.tx_hz || c.rx_hz) === c.rx_hz ? " dim" : "")}, mhz(c.tx_hz || c.rx_hz)), el("td", {class: "dim"}, details(c))],
    words: (c, n) => `${n} ${c.name} ${LABEL[c.mode]} ${mhz(c.rx_hz)} ${mhz(c.tx_hz)} ${details(c)}`, editor: channelEditor, bulk: bulkEdit,
    make: () => { const now = App.cp.channel[App.at.channel]; return now ? Model.clean("channel", {...now, name: ""}) : Model.newChannel(); },
    sorts: [["byName", byText], ["byFrequency", (a, b) => a.rx_hz - b.rx_hz], ["closeGaps", null]]});
}

/* ---- contacts ---- */
function contactEditor(side, p, n, changed, again) {
  const set = (k, redraw) => v => { p[k] = v; changed(); if (redraw) again(); };
  const modes = Model.MODES.filter(Model.byNumber), used = Model.users(App.cp, "contact", n).filter(([k]) => k === "channel");
  side.replaceChildren(el("div", {class: "drawer-head"}, el("h3", {}, t("contactN", n))),
    section("", field(t("name"), nameInput(p.name, set("name")), true),
      field(t("kind"), select([["group", t("group")], ["private", t("private")], ["all", t("all")], ...(["group", "private", "all"].includes(p.kind) ? [] : [[p.kind, known(p.kind) ? t(p.kind) : p.kind]])], p.kind, set("kind", true))),
      p.kind === "group" || p.kind === "private" ? field(t("id"), input(p.number, set("number"), whole(1, 16777215), v => v || "", {inputMode: "numeric"})) : null),
    section(t("forModes"), modes.map(m => check(LABEL[m], p.modes.includes(m), v => { p.modes = Model.MODES.filter(x => x === m ? v : p.modes.includes(x)); changed(); })), el("p", {class: "note"}, t("forModesHint"))),
    section(t("usedBy"), el("p", {class: "note"}, used.length ? used.slice(0, 12).map(([, c]) => titleOf("channel", c)).join(", ") + (used.length > 12 ? " …" : "") : t("none"))));
}
function contactPage(main) {
  tablePage(main, {table: "contact", title: t("contacts"), heads: [t("name"), t("kind"), t("id"), t("forModes")],
    cells: p => [el("td", {class: "name"}, p.name), el("td", {}, known(p.kind) ? t(p.kind) : p.kind), el("td", {class: "mono"}, p.kind === "all" ? "" : p.kind === "callsign" ? p.call : p.number), el("td", {class: "dim"}, p.modes.map(m => LABEL[m] ?? m).join(", "))],
    words: (p, n) => `${n} ${p.name} ${p.number} ${p.call} ${known(p.kind) ? t(p.kind) : ""}`, editor: contactEditor, make: () => Model.newContact(),
    sorts: [["byName", byText], ["byNumber", (a, b) => a.number - b.number], ["closeGaps", null]]});
}

/* ---- zones: the list, what is in it, what could be ---- */
function zonePage(main) {
  const cp = App.cp, numbers = () => Model.numbers(cp, "zone"), left = el("div", {class: "items"}), inside = el("div", {class: "items"}), rest = el("div", {class: "items"}), name = el("div", {class: "name-edit"}), count = el("span", {class: "count"});
  if (!cp.zone[App.at.zone]) App.at.zone = numbers()[0] ?? 0;
  const label = n => { const c = cp.channel[n]; return [el("span", {class: "n"}, n), el("span", {class: "grow"}, c ? c.name || mhz(c.rx_hz) : "?"), c ? el("span", {class: "sub"}, mhz(c.rx_hz)) : null, c ? pill(c.mode) : null]; };
  const act = f => e => { e.stopPropagation(); f(); App.changed(); draw(); };
  const swap = (list, i, d) => { if (i + d >= 0 && i + d < list.length) [list[i], list[i + d]] = [list[i + d], list[i]]; };
  const move = d => act(() => { const order = numbers(), i = order.indexOf(App.at.zone), to = i + d; if (i < 0 || to < 0 || to >= order.length) return; const place = order[to]; swap(order, i, d); Model.reorder(cp, "zone", order); App.at.zone = place; });
  function draw() {
    const z = cp.zone[App.at.zone];
    left.replaceChildren(...numbers().map(n => el("div", {class: "item" + (n === App.at.zone ? " selected" : ""), tabIndex: 0, onclick: () => { App.at.zone = n; draw(); }, onkeydown: e => { if (e.key === "Enter") { App.at.zone = n; draw(); } }},
      el("span", {class: "n"}, n), el("span", {class: "grow"}, cp.zone[n].name), el("span", {class: "sub"}, cp.zone[n].channels.length))));
    if (!z) { left.append(el("div", {class: "empty"}, t("noneYet"))); name.replaceChildren(); inside.replaceChildren(); rest.replaceChildren(); count.textContent = ""; return; }
    name.replaceChildren(field(t("name"), nameInput(z.name, v => { z.name = v; App.changed(); draw(); })));
    count.textContent = ` ${z.channels.length} / 96`;
    const list = z.channels;
    inside.replaceChildren(...list.map((n, i) => el("div", {class: "item"}, label(n), el("span", {class: "acts"}, iconButton("up", t("up"), act(() => swap(list, i, -1))), iconButton("down", t("down"), act(() => swap(list, i, 1))), iconButton("x", t("remove"), act(() => list.splice(i, 1)), "danger")))));
    const f = App.filter.zone;
    rest.replaceChildren(...Model.numbers(cp, "channel").filter(n => !list.includes(n) && (!f || `${n} ${cp.channel[n].name} ${mhz(cp.channel[n].rx_hz)} ${LABEL[cp.channel[n].mode]}`.toLowerCase().includes(f)))
      .map(n => el("div", {class: "item", title: t("add"), tabIndex: 0, onkeydown: e => { if (e.key === "Enter") e.target.click(); }, onclick: act(() => { if (list.length >= 96) toast(t("zoneFull")); else list.push(n); })}, el("span", {class: "add"}, "+"), label(n))));
  }
  main.append(el("div", {class: "page-head"}, el("h2", {}, t("zones"))), el("div", {class: "columns"},
    el("div", {class: "card"}, el("div", {class: "card-head"}, el("h3", {}, t("zones")), iconButton("plus", t("add"), act(() => { const n = Model.free(cp, "zone"); if (!n) { toast(t("full")); return; } cp.zone[n] = Model.newZone({name: t("newZone", n)}); App.at.zone = n; })),
      iconButton("up", t("up"), move(-1)), iconButton("down", t("down"), move(1)),
      iconButton("trash", t("delete"), async () => { const n = App.at.zone; if (!cp.zone[n] || !await ask(t("deleteAsk", titleOf("zone", n)), "", t("delete"), "danger")) return; Model.remove(cp, "zone", [n]); App.at.zone = numbers()[0] ?? 0; App.changed(); draw(); }, "danger")), left),
    el("div", {class: "card"}, name, el("div", {class: "card-head"}, el("h3", {}, t("inZone"), count)), inside),
    el("div", {class: "card"}, el("div", {class: "card-head"}, el("h3", {}, t("available")), searchBox(App.filter.zone, f => { App.filter.zone = f; draw(); })), rest)));
  draw();
}

/* ---- the identities ---- */
function stationPage(main) {
  const cp = App.cp, body = el("tbody"), most = CP.table("station").count;
  const set = (n, k) => v => { cp.station[n] = Model.clean("station", {...cp.station[n], [k]: v}); if (Model.same("station", cp.station[n], null)) delete cp.station[n]; App.changed(); };
  const cell = (label, control) => { control.setAttribute("aria-label", label); return el("td", {}, control); };
  for (const n of range(1, most)) {
    const s = cp.station[n] ?? {}, now = (cp.settings.station || 1) === n, id = hi => v => v === "" ? 0 : whole(0, hi)(v);
    body.append(el("tr", {}, cell(t("inUse"), el("input", {type: "radio", name: "station", checked: now, onchange: () => { cp.settings.station = n; App.changed(); }})), el("td", {class: "num"}, n), cell(t("name"), nameInput(s.name ?? "", set(n, "name"))),
      cell(t("call"), input(s.call ?? "", set(n, "call"), v => /^[A-Z0-9/-]{0,8}$/.test(v.toUpperCase()) ? v.toUpperCase() : null)), cell(t("dmrId"), input(s.dmr_id ?? 0, set(n, "dmr_id"), id(16777215), v => v || "", {inputMode: "numeric"})), cell(t("nxdnId"), input(s.nxdn_id ?? 0, set(n, "nxdn_id"), id(65519), v => v || "", {inputMode: "numeric"}))));
  }
  main.append(el("div", {class: "page-head"}, el("h2", {}, t("stations"))), el("p", {class: "note"}, t("stationText")),
    el("div", {class: "card scroll"}, el("table", {class: "grid form"}, el("thead", {}, el("tr", {}, [t("inUse"), t("number"), t("name"), t("call"), t("dmrId"), t("nxdnId")].map(h => el("th", {}, h)))), body)));
}

/* ---- the settings ---- */
function settingsPage(main) {
  const s = App.cp.settings, D = Model.defaults, set = k => v => { s[k] = v; App.changed(); };
  const line = (label, control) => { control.setAttribute("aria-label", label); return el("div", {class: "set-row"}, el("label", {}, label), el("div", {class: "set-control"}, control)); };
  const lights = [0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120], light = s.light_s ?? D.light_s;
  if (!lights.includes(light)) lights.push(light);
  const zones = [...new Set([...range(-12, 14).map(h => 48 + 4 * h), 10, 34, 62, 66, 70, 71, 74, 83, 86, 90, 99, ...(s.utc_15min === undefined ? [] : [s.utc_15min])])].sort((a, b) => a - b);
  const zoneName = v => { const q = v - 48, m = Math.abs(q); return q ? `UTC${q < 0 ? "−" : "+"}${Math.floor(m / 4)}${m % 4 ? ":" + String(m % 4 * 15).padStart(2, "0") : ""}` : "UTC"; };
  main.append(el("div", {class: "page-head"}, el("h2", {}, t("settings"))), el("div", {class: "card settings"},
    line(t("volume"), select(range(0, 9).map(v => [v, v]), s.volume ?? D.volume, set("volume"))), line(t("muted"), select([[0, t("on")], [1, t("off")]], s.muted ?? D.muted, set("muted"))),
    line(t("brightness"), select(range(1, 10).map(v => [v, v]), s.brightness ?? D.brightness, set("brightness"))), line(t("light"), select(lights.map(v => [v, v ? t("seconds", v) : t("lightAlways")]), light, set("light_s"))),
    line(t("radioLanguage"), select([["", "English"], ...languageFiles().map(j => [j.code, j.name]), ...(s.language && !languageFiles().some(j => j.code === s.language) ? [[s.language, s.language]] : [])], s.language ?? "", v => { if (v) s.language = v; else delete s.language; App.changed(); })),
    line(t("timeZone"), select([["", t("notSet")], ...zones.map(v => [v, zoneName(v)])], s.utc_15min ?? "", v => { if (v === "") delete s.utc_15min; else s.utc_15min = Number(v); App.changed(); })),
    line(t("gpsTime"), select([[1, t("on")], [0, t("off")]], s.gps ?? D.gps, set("gps")))), el("p", {class: "note"}, t("timeText")));
}
const PAGES = [["codeplug", ["channel", "channels", channelPage], ["zone", "zones", zonePage], ["contact", "contacts", contactPage]], ["radio", ["station", "stations", stationPage], ["settings", "settings", settingsPage]]];
