/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The pages for what is on the radio beside the codeplug: IDs, languages and fonts, the firmware, a backup; and the CSV dialog. */
const kb = n => t("kb", Math.ceil(n / 1024).toLocaleString(language.code)), many = n => n.toLocaleString(language.code), dateOf = s => s ? `${String(s).slice(0, 4)}-${String(s).slice(4, 6)}-${String(s).slice(6, 8)}` : "";
const onRadio = () => link?.connected ? link.files : null;
const paragraph = (...x) => el("p", {class: "text"}, ...x), cardOf = (title, ...x) => el("div", {class: "card box"}, title ? el("h3", {}, title) : null, ...x), titled = (key, ...more) => el("div", {class: "page-head"}, el("h2", {}, t(key)), el("div", {class: "spacer"}), more);
const saveAs = (data, name, type) => { const a = el("a", {download: name, href: URL.createObjectURL(new Blob([data], {type}))}); document.body.append(a); a.click(); a.remove(); setTimeout(() => URL.revokeObjectURL(a.href), 10000); };
/* a button that opens files */
const opener = (label, accept, f, multiple = false, cls = "") => { const i = el("input", {type: "file", accept, multiple, hidden: true, onchange: () => { const l = [...i.files]; i.value = ""; if (l.length) f(l); }}); return el("span", {}, i, button(label, "open", () => i.click(), cls)); };
/* how full the flash is, or will be, with these files: [{kind, length}] */
function spaceBar(files) {
  const sum = k => files.filter(f => f.kind === k).reduce((n, f) => n + Res.up(f.length), 0), parts = [["IDS", "ids"], ["FONT", "fontsWord"], ["LANG", "languagesWord"], ["SATS", "sats"], ["SSB", "patch"]].map(([k, key]) => [k, key, sum(k)]), left = Res.ROOM - parts.reduce((n, p) => n + p[2], 0);
  return el("div", {}, el("div", {class: "space" + (left < 0 ? " over" : "")}, parts.map(([k, , n]) => el("div", {class: k, style: `width:${100 * n / Math.max(Res.ROOM, Res.ROOM - left)}%`}))),
    el("p", {class: "legend"}, parts.map(([k, key, n]) => [el("i", {class: k}), `${t(key)} ${kb(n)}　`]), t(left < 0 ? "spaceOver" : "spaceLeft", kb(Res.ROOM), kb(Math.abs(left)))));
}
async function writeFiles(changes, after = () => {}) {
  await work("writing", async () => {
    const t0 = performance.now(), n = await link.resources(await changes(), progress).catch(e => { throw e.message === "noRoom" && e.more ? new Error(t("noRoom", ...e.more)) : e; });
    after(); App.render();
    toast(n ? t("filesDone", kb(n * 1024), Math.round((performance.now() - t0) / 1000)) : t("filesSame"), 6000);
  });
}

/* ---- the list of IDs ---- */
const Ids = {lists: {}, names: true, nxdn: true, countries: null, made: null, state: "", round: 0};
async function makeIds() {
  const round = ++Ids.round;
  Ids.made = null; Ids.state = Ids.lists.dmr || Ids.lists.nxdn ? "idsMaking" : "";
  if (App.tab === "ids") App.render();
  if (!Ids.state) return;
  try { const made = await Ids.worker.ask({make: true, nxdn: Ids.nxdn && !!Ids.lists.nxdn, names: Ids.names, countries: Ids.countries}); if (round === Ids.round) { Ids.made = made; Ids.state = ""; } }
  catch (e) { if (round === Ids.round) Ids.state = why(e); }
  if (round === Ids.round && App.tab === "ids") App.render();
}
async function openIds(files) {
  Ids.worker ??= new IdsWorker();
  for (const f of files) {
    toast(t("idsReading", f.name), 60000);
    try {
      const text = await f.text(), nxdn = Number(/\n"?(\d+)/.exec(text.slice(0, 2000))?.[1] ?? 1e6) < 65536;      // which list it is, by its first number
      Ids.lists[nxdn ? "nxdn" : "dmr"] = {name: f.name, date: new Date(f.lastModified).toLocaleDateString(language.code), ...await Ids.worker.ask({text, nxdn})};
      if (!nxdn) Ids.countries = null;
      toast(t("opened", f.name));
    } catch (e) { toast(t("badFile", why(e)), 8000); }
  }
  await makeIds();
}
async function pickCountries() {
  const all = Ids.lists.dmr.countries, on = new Set(Ids.countries ?? all.map(c => c[0])), list = el("div", {class: "pick-list"}), total = el("p", {class: "text"});
  let f = "";
  const count = () => { total.textContent = t("idsPicked", on.size, many(all.reduce((n, [c, k]) => n + (on.has(c) ? k : 0), 0))); };
  const draw = () => { list.replaceChildren(...all.filter(([c]) => c.toLowerCase().includes(f)).map(([c, k]) => check(`${c || "?"} · ${many(k)}`, on.has(c), v => { if (v) on.add(c); else on.delete(c); count(); }))); count(); };
  draw();
  const go = await dialog(t("countries"), el("div", {}, el("div", {class: "choices"}, searchBox("", v => { f = v; draw(); }), button(t("allOfThem"), null, () => { for (const [c] of all) on.add(c); draw(); }), button(t("noneOfThem"), null, () => { on.clear(); draw(); })), total, list), [[t("cancel"), null, "ghost"], [t("apply"), true, "primary"]]);
  if (!go) return;
  Ids.countries = on.size === all.length ? null : [...on]; makeIds();
}
function idsPage(main) {
  const {dmr, nxdn} = Ids.lists, files = onRadio(), there = files?.find(f => f.kind === "IDS"), away = (name, text) => el("a", {href: "https://radioid.net/static/" + name, target: "_blank", rel: "noopener"}, text);
  const line = (l, key) => l ? el("p", {class: "line"}, t(key, many(l.count), l.name, l.date)) : null, how = (v, label, example) => el("label", {class: "check"}, el("input", {type: "radio", name: "idsHow", checked: Ids.names === v, onchange: () => { Ids.names = v; makeIds(); }}), el("span", {class: "grow"}, label), el("span", {class: "dim"}, example));
  const room = files && Ids.made ? [...files.filter(f => f.kind !== "IDS"), {kind: "IDS", length: Ids.made.length}] : files;
  main.append(titled("ids"), el("div", {class: "boxes"},
    cardOf(t("idsOnRadio"), paragraph(!files ? t("connectFirst") : there ? t("idsThere", kb(there.length), dateOf(there.stamp)) : t("idsNone")), there ? button(t("idsRemove"), "trash", async () => { if (await ask(t("idsRemove"), t("idsRemoveText"), t("delete"), "danger")) writeFiles(() => [{kind: "IDS", name: there.name, data: null}]); }, "danger") : null),
    cardOf("1. " + t("idsLists"), paragraph(t("idsGet"), " ", away("user.csv", t("idsDmrList")), ", ", away("nxdn.csv", t("idsNxdnList"))), line(dmr, "idsDmr"), line(nxdn, "idsNxdn"), opener(t("idsOpen"), ".csv", openIds, true)),
    dmr || nxdn ? cardOf("2. " + t("idsWhat"), how(false, t("idsCalls"), "N0CALL · Canada"), how(true, t("idsNames"), "N0CALL · John, Canada"),
      el("div", {class: "choices"}, dmr ? button(Ids.countries ? t("idsSome", Ids.countries.length) : t("idsWorld"), null, pickCountries) : null, nxdn ? check(t("idsWithNxdn"), Ids.nxdn, v => { Ids.nxdn = v; makeIds(); }) : null)) : null,
    dmr || nxdn ? cardOf("3. " + t("writeIds"), paragraph(Ids.made ? t("idsMade", kb(Ids.made.length)) : known(Ids.state) ? t(Ids.state) : Ids.state), room ? spaceBar(room) : null,
      button(t("writeIds"), "upload", () => writeFiles(() => [{kind: "IDS", name: there?.name ?? "all", data: Ids.made}]), "primary")) : null));
  const go = main.querySelector(".box:last-child button.primary"); if (go) go.disabled = !files || !Ids.made;
}

/* ---- languages and fonts ---- */
const Langs = {ticks: new Map(), of: null};        // ticks: what differs from what the radio has
const FONT_SETS = [["latin", ["latin14", "latin16", "latin26"], "fontLatin"], ["han", ["han14", "han16"], "fontHan"], ["hanBig", ["han26"], "fontHanBig"]];
function languageFiles() { return LANGUAGES.filter(j => j.code !== "en" && j.strings); }      // for the radio, which has English itself
/* All languages among these files: those of a folder, or single ones */
async function openLanguages(list) {
  const got = [], bad = [];
  for (const f of list.filter(f => f.name.toLowerCase().endsWith(".json"))) {
    let j = null;
    try { if (f.size < 1 << 20) j = JSON.parse(await f.text()); } catch (e) { /* no JSON */ }
    if (!isLanguage(j)) bad.push(f.name); else if (j.code !== "en") got.push(j);
  }
  if (!got.length) { toast(t("languagesNone", bad.join(", ")), 10000); return; }
  for (const j of got) {
    putLanguage(j);
    if (onRadio() && j.strings) { Langs.ticks.set("LANG." + j.code, true); for (const n of Res.needs(j)) Langs.ticks.set(n, true); }
  }
  texts();
  toast(t("languagesFound", got.length, got.map(j => j.name).join(", ")) + (bad.length ? "\n" + t("languagesNot", bad.join(", ")) : ""), 8000);
}
function languagesPage(main) {
  const files = onRadio(), has = (kind, name) => files?.find(f => f.kind === kind && f.name === name);
  if (Langs.of !== files) { Langs.of = files; Langs.ticks.clear(); }
  const rows = LANGUAGES.filter(j => j.code !== "en").map(j => { const data = Res.language(j), f = has("LANG", j.code); return {id: "LANG." + j.code, j, data, there: !!f, same: f && f.length === data.length && f.crc === CP.crc32(data), needs: Res.needs(j)}; });
  for (const f of files?.filter(f => f.kind === "LANG" && !rows.some(r => r.j.code === f.name)) ?? []) rows.push({id: "LANG." + f.name, code: f.name, there: true, same: true, needs: []});      // one that this software does not have
  const fonts = FONT_SETS.map(([id, names, key]) => { const l = names.map(n => [CP_FONTS.find(f => f[0] === n), has("FONT", n)]); return {id, names, key, size: l.reduce((n, [f]) => n + Res.up(f[1]), 0), there: l.some(([, f]) => f), same: l.every(([c, f]) => f && f.length === c[1] && f.crc === c[2])}; });
  const empty = r => r.j && !r.j.strings && !r.there, on = r => !empty(r) && (Langs.ticks.get(r.id) ?? r.there), state = r => t(!files ? "" : !r.there ? "notThere" : r.same ? "there" : "thereOld");
  const tick = r => { const i = el("input", {type: "checkbox", checked: on(r), disabled: !files || empty(r), "aria-label": r.j?.name ?? r.code ?? t(r.key), onchange: () => {
    Langs.ticks.set(r.id, i.checked);
    if (i.checked) for (const n of r.needs ?? []) Langs.ticks.set(n, true);
    App.render(); }}); return i; };
  const lack = rows.filter(r => on(r)).flatMap(r => r.needs.filter(n => !on(fonts.find(f => f.id === n))).map(n => t("needsFont", r.j.name, t(fonts.find(f => f.id === n).key))));
  const work = [...rows.filter(r => r.j || !on(r)), ...fonts].filter(r => on(r) ? !r.same : r.there);
  const after = !files ? null : [...files.filter(f => f.kind !== "LANG" && f.kind !== "FONT"), ...rows.filter(on).map(r => ({kind: "LANG", length: r.data?.length ?? 4096})), ...fonts.filter(on).map(f => ({kind: "FONT", length: f.size}))];
  const go = button(t("writeFonts"), "upload", () => writeFiles(async () => {
    const out = [];
    for (const r of work) if (r.names) for (const n of r.names) out.push({kind: "FONT", name: n, data: on(r) ? await Res.font(n) : null}); else out.push({kind: "LANG", name: r.j?.code ?? r.code, data: on(r) ? r.data : null});
    return out;
  }), "primary");
  go.disabled = !files || !work.length || !!lack.length;
  const faults = j => { const l = j ? Res.wrong(j) : []; return l.length ? button(t("languageFaults", l.length), null, () => dialog(j.name, el("div", {}, paragraph(t("languageFaultsText")), el("div", {class: "pick-list"}, l.map(([k, s]) => el("p", {class: "line"}, el("b", {}, k), " ", s)))), [[t("close"), null, "ghost"]])) : null; };
  const away = j => j && !builtIn(j.code) ? iconButton("x", t("languageForget"), () => { putLanguage(j, true); texts(); }) : null;
  const folder = el("input", {type: "file", hidden: true, onchange: () => { const l = [...folder.files]; folder.value = ""; if (l.length) openLanguages(l); }}); folder.webkitdirectory = true;
  const table = (heads, body) => el("div", {class: "card scroll"}, el("table", {class: "grid form"}, el("thead", {}, el("tr", {}, el("th", {class: "tick"}), heads.map(h => el("th", {}, h)))), el("tbody", {}, body)));
  main.append(titled("languages", folder, button(t("languageFolder"), "open", () => folder.click()), opener(t("languageFile"), ".json", openLanguages, true), go),
  el("div", {class: "boxes"}, el("p", {class: "note"}, t(files ? "languagesText" : "connectFirst")),
    table([t("radioLanguage"), t("translated"), t("translatedCps"), t("fontNeeded"), t("onRadio")], [el("tr", {}, el("td", {class: "tick"}, el("input", {type: "checkbox", checked: true, disabled: true})), el("td", {class: "name"}, "English"), el("td", {}, "100 %"), el("td", {}, "100 %"), el("td", {class: "dim"}, t("none")), el("td", {}, t("builtIn"))),
      ...rows.map(r => el("tr", {}, el("td", {class: "tick"}, tick(r)), el("td", {class: "name"}, r.j?.name ?? r.code), el("td", {}, r.j ? Res.done(r.j) + " %" : "", " ", faults(r.j), away(r.j)), el("td", {}, r.j ? Res.doneCps(r.j) + " %" : ""), el("td", {class: "dim"}, r.needs.map(n => t(fonts.find(f => f.id === n).key)).join(", ") || t("none")), el("td", {}, state(r))))]),
    table([t("fonts"), t("size"), t("onRadio")], fonts.map(f => el("tr", {}, el("td", {class: "tick"}, tick(f)), el("td", {class: "name"}, t(f.key)), el("td", {class: "mono"}, kb(f.size)), el("td", {}, state(f))))),
    lack.length ? el("p", {class: "hint"}, lack.join("\n")) : null, after ? cardOf("", spaceBar(after)) : null));
}

/* ---- the firmware ---- */
const Fw = {name: "", open: null};
async function openFirmware(file) {
  try { Fw.open = Firmware.open(new Uint8Array(await file.arrayBuffer())); Fw.name = file.name; } catch (e) { Fw.open = null; toast(t("badFile", why(e)), 8000); }
  App.tab = "firmware"; App.render();
}
async function flash() {
  if (!Link.supported()) { toast(t("noSerial"), 10000); return; }
  if (!await ask(t("flash"), t("flashText", Fw.open.version || Fw.name), t("flash"))) return;
  await work("flashing", async () => {
    const l = link ?? new Link();
    if (!l.connected) {                                     // perhaps there is no firmware that could answer
      l.lost = () => { link = null; if (!busy) { toast(t("cableOut")); App.render(); } };
      try { await l.plug(); } catch (e) { if (e.name === "NotFoundError") return; throw e.name === "NetworkError" || e.name === "InvalidStateError" ? new Error("portBusy") : e; }
      link = l;
    }
    try { await Firmware.write(l, Fw.open, progress, () => toast(t("flashOffOn"), 60000)); }
    catch (e) { await l.close(); link = null; $("toast").hidden = true; await dialog(t("flash"), paragraph(t("flashBroken", why(e))), [[t("ok"), true, "primary"]]); return; }
    try { await l.hello(); toast(t("flashDone", l.firmware), 8000); } catch (e) { link = null; toast(t("flashDone", Fw.open.version) + "\n" + why(e), 10000); }
  });
  App.render();
}
function firmwarePage(main) {
  const on = onRadio();
  main.append(titled("firmwarePage"), el("div", {class: "boxes"},
    cardOf(t("onRadio"), paragraph(on ? link.firmware : t("notConnected"))),
    cardOf(t("newFirmwareFile"), paragraph(Fw.open ? `${Fw.name}　${Fw.open.version}　${kb(Fw.open.image.length)}` : t("firmwareText")), opener(t("firmwareOpen"), ".btf,.bin", ([f]) => openFirmware(f))),
    Fw.open ? cardOf(t("flash"), paragraph(t("flashHow")), button(t("flash"), "upload", flash, "primary")) : null));
}

/* ---- the whole flash as a file ---- */
const Backup = {name: "", open: null};
async function openBackup(file) {
  try { Backup.open = Res.openBackup(new Uint8Array(await file.arrayBuffer())); Backup.name = file.name; } catch (e) { Backup.open = null; toast(t("badFile", why(e)), 8000); }
  App.tab = "backup"; App.render();
}
function backupPage(main) {
  const on = !!onRadio(), b = Backup.open, cp = b?.found ? Model.fromPages(b.pages) : null;
  const save = button(t("backupSave"), "download", () => work("reading", async () => {
    const data = await link.backup(progress), d = new Date(), own = Res.openBackup(data), call = own.found ? Model.fromPages(own.pages) : null, two = n => String(n).padStart(2, "0");
    saveAs(data, `Myna-${(call?.station[call.settings.station || 1]?.call || "backup").replace(/[^\w-]/g, "-")}-${d.getFullYear()}${two(d.getMonth() + 1)}${two(d.getDate())}.bin`, "application/octet-stream"); toast(t("backupDone"), 6000);
  }), "primary");
  save.disabled = !on;
  const back = b?.files.length ? button(t("backupFiles"), "upload", async () => {
    if (!await ask(t("backupFiles"), t("backupFilesText"), t("write"))) return;
    writeFiles(() => [...b.files.map(({kind, name, data, stamp}) => ({kind, name, data, stamp})), ...link.files.filter(f => !b.files.some(x => Res.id(x) === Res.id(f))).map(({kind, name}) => ({kind, name, data: null}))]);
  }) : null;
  if (back) back.disabled = !on;
  main.append(titled("backup"), el("div", {class: "boxes"},
    cardOf(t("backupMake"), paragraph(t("backupText")), save),
    cardOf(t("restore"), paragraph(b ? Backup.name : t("restoreText")), cp ? el("p", {class: "line"}, t("backupHas", ...counts(cp))) : b ? el("p", {class: "line"}, t("backupNoCodeplug")) : null,
      b ? el("p", {class: "line"}, b.files.length ? t("backupHasFiles", b.files.length, kb(b.files.reduce((n, f) => n + Res.up(f.length), 0))) : t("backupNoFiles")) : null,
      el("div", {class: "choices"}, opener(t("backupOpen"), ".bin", ([f]) => openBackup(f)), cp ? button(t("backupCodeplug"), "channel", async () => { if (!await maybeLose("newOver", t("open"))) return; fileName = ""; keptRadio = null; keptFile = null; App.tab = "channel"; show(cp, null); toast(t("backupOpened"), 8000); }) : null, back))));
}
PAGES.push(["resources", ["ids", "ids", idsPage], ["languages", "languages", languagesPage]], ["tools", ["firmware", "firmwarePage", firmwarePage], ["backup", "backup", backupPage]]);

/* ---- CSV ---- */
const csvName = {channel: "Channels.csv", zone: "Zones.csv", contact: "Contacts.csv"}, tableText = {channel: "channels", zone: "zones", contact: "contacts"};
async function csvDialog() {
  let files = null;
  await dialog("CSV", el("div", {}, el("h4", {}, t("csvOut")), el("div", {class: "choices"}, Object.keys(csvName).map(k => button(t(tableText[k]), "download", () => saveAs(Csv.write(App.cp, k), csvName[k], "text/csv")))),
    el("h4", {}, t("csvIn")), paragraph(t("csvText")), opener(t("csvOpen"), ".csv", l => { files = l; document.querySelector("dialog").close(); }, true, "primary")), [[t("close"), null, "ghost"]]);
  if (files) await importCsv(files);
}
async function importCsv(list) {
  const read = [];
  for (const f of list) try { read.push({name: f.name, ...Csv.read(new Uint8Array(await f.arrayBuffer()))}); } catch (e) { toast(t("badFile", `${f.name}: ${why(e)}`), 8000); return; }
  const wrong = read.flatMap(f => f.wrong.map(([row, what]) => `${f.name} ${t("csvRow", row)} ${what}`));
  const how = await dialog(t("csvIn"), el("div", {}, read.map(f => el("p", {class: "line"}, t("csvFound", f.name, f.list.length, t(tableText[f.table])))), wrong.length ? [el("p", {class: "hint"}, t("csvWrong", wrong.length)), el("div", {class: "pick-list"}, wrong.slice(0, 200).map(w => el("p", {class: "line"}, w)))] : null, paragraph(t("csvHow"))),
    [[t("cancel"), null, "ghost"], [t("csvReplace"), "replace", "danger"], [t("csvAdd"), "add", "primary"]]);
  if (!how) return;
  const {cp, done, missing} = Csv.apply(App.cp, read, how === "replace");
  App.tab = read.some(f => f.table === "channel") ? "channel" : read[0].table; show(cp, App.base);
  toast(t("csvDone", done.channel ?? 0, done.contact ?? 0, done.zone ?? 0) + (missing.length ? "\n" + t("csvMissing", [...new Set(missing)].slice(0, 12).join(", ")) : ""), 10000);
}
