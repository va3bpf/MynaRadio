/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The page: files, the cable, what was not kept yet. */
let link = null, busy = false, keptFile = null, keptRadio = null, fileName = "";
const say = () => Model.toFile(App.cp);
const why = e => known(e.message) ? t(e.message) : e.message;

/* ---- what is shown ---- */
function unsaved() { const now = say(); return {file: now !== keptFile, radio: keptRadio !== null && now !== keptRadio}; }
function marks() {
  const u = unsaved();
  $("save").classList.toggle("unsaved", u.file); $("write").classList.toggle("unsaved", u.radio);
  $("unsaved").textContent = [u.radio ? t("unsavedRadio") : "", u.file ? t("unsavedFile") : ""].filter(x => x).join(" · ");
  document.title = (u.file || u.radio ? "● " : "") + t("title");
}
function buttons() {
  const on = !!link?.connected;
  $("read").disabled = $("write").disabled = !on || busy;
  for (const id of ["new", "open", "csv", "connect"]) $(id).disabled = busy;
  $("connect").lastChild.textContent = t(on ? "disconnect" : "connect");
  $("dot").classList.toggle("on", on);
  $("content").inert = busy;
  if (!busy) $("status").textContent = on ? `${t("connected")} · ${t("firmware", link.firmware)}` : t("notConnected");
}
function progress(done, total) { $("progress").hidden = !total; $("progress").firstElementChild.style.width = total ? 100 * done / total + "%" : 0; }
function nav() {
  $("nav").replaceChildren(...PAGES.flatMap(([group, ...pages]) => [el("div", {class: "side-label"}, t(group)), ...pages.map(([tab, title]) =>
    el("button", {class: "tab" + (tab === App.tab ? " active" : ""), "data-tab": tab, onclick: () => { App.tab = tab; App.ticked.clear(); App.render(); }}, icon(tab), el("span", {class: "grow"}, t(title)), ["channel", "zone", "contact"].includes(tab) ? el("span", {class: "badge"}, Model.numbers(App.cp, tab).length || "") : null))]));
}
let later = 0;
App.changed = () => { clearTimeout(later); later = setTimeout(() => { nav(); marks(); }, 60); };
App.render = () => { nav(); $("content").replaceChildren(); PAGES.flatMap(p => p.slice(1)).find(p => p[0] === App.tab)[2]($("content")); marks(); buttons(); };
function show(cp, base) {
  App.cp = cp; App.base = base;
  App.ticked.clear();
  for (const k of ["channel", "contact", "zone"]) if (!cp[k][App.at[k]]) App.at[k] = Model.numbers(cp, k)[0] ?? 0;
  App.render();
}
function texts() {
  document.documentElement.lang = language.code;
  for (const e of document.querySelectorAll("[data-t]")) e.textContent = t(e.dataset.t);
  $("language").replaceChildren(...LANGUAGES.filter(l => l.cps).map(l => el("option", {value: l.code, selected: l === language}, l.name)));
  App.render();
}

/* ---- files ---- */
const risk = () => { const u = unsaved(); return u.file && (keptRadio === null || u.radio); };      // what is neither in a file nor on the radio
async function maybeLose(key, yes) { return !risk() || await ask(yes, t(key), t("go")); }
async function newOne() { if (await maybeLose("newOver", t("new"))) { fileName = ""; keptRadio = null; const cp = Model.empty(); keptFile = Model.toFile(cp); show(cp, null); } }
async function openFile(file) {
  let cp;
  try { cp = Model.fromFile(await file.text()); } catch (e) { toast(known(e.message) ? t(e.message) : t("badFile", e.message), 8000); return; }
  if (!await maybeLose("newOver", t("open"))) return;
  fileName = file.name; keptRadio = null; keptFile = Model.toFile(cp);
  show(cp, null);
  toast(t("opened", file.name));
}
function saveFile() {
  const own = App.cp.station[App.cp.settings.station || 1]?.call;
  saveAs(say(), fileName || (own || "codeplug").replace(/[^\w-]/g, "-") + ".bt9000", "application/json");
  keptFile = say(); marks();
}

async function openAny(list) {                              // dropped on the page
  const name = list[0].name.toLowerCase();
  if (name.endsWith(".btf")) await openFirmware(list[0]);
  else if (name.endsWith(".bin")) await (list[0].size === 0x400000 ? openBackup : openFirmware)(list[0]);
  else if (name.endsWith(".json")) { App.tab = "languages"; await openLanguages(list); }
  else if (!name.endsWith(".csv")) await openFile(list[0]);
  else if (/^\uFEFF?"?RADIO_ID/i.test(await list[0].slice(0, 40).text())) { App.tab = "ids"; await openIds(list); }
  else await importCsv(list);
}

/* ---- the radio ---- */
async function work(status, f) {
  if (busy) return;
  busy = true; $("status").textContent = t(status); buttons();
  try { await f(); }
  catch (e) { toast(t("failed", why(e)), 8000); }
  finally { busy = false; progress(0, 0); buttons(); }
}
async function connect() {
  if (link?.connected) { await link.close(); link = null; App.render(); return; }
  if (!Link.supported()) { toast(t("noSerial"), 10000); return; }
  await work("connecting", async () => {
    const l = new Link();
    l.lost = () => { link = null; if (!busy) { toast(t("cableOut")); App.render(); } };
    try { await l.connect(); link = l; }
    catch (e) {
      if (e.name === "NotFoundError") return;                // no port was picked
      throw e.name === "NetworkError" || e.name === "InvalidStateError" ? new Error("portBusy") : e;
    }
    App.render();
  });
}
const counts = cp => ["channel", "contact", "zone"].map(k => Model.numbers(cp, k).length);
const partial = pages => !!CP.decodeSettings(pages[CP.format.settings.id + ".0"]).writing;
async function readRadio() {
  if (!await maybeLose("readOver", t("read"))) return;
  await work("reading", async () => {
    const pages = await link.readAll(progress), cp = Model.fromPages(pages);
    keptRadio = keptFile = Model.toFile(cp); fileName = "";
    show(cp, Model.copy(cp));
    toast(partial(pages) ? t("partial") : t("readDone", ...counts(cp)), partial(pages) ? 10000 : 4000);
  });
}
async function problems() {                                 // true: write
  const list = Model.check(App.cp).sort((a, b) => b.stop - a.stop), stop = list.some(p => p.stop);
  if (!list.length) return true;
  const go = p => { document.querySelector("dialog").finish(null); App.tab = p.table; if (p.table in App.at) { App.at[p.table] = p.n; App.filter[p.table] = ""; } App.render(); };
  return dialog(t("problems"), el("div", {}, el("p", {class: "text"}, t(stop ? "problemsStop" : "problemsWarn")), el("div", {class: "pick-list"}, list.slice(0, 300).map(p =>
    el("button", {class: "problem" + (p.stop ? " stop" : ""), onclick: () => go(p)}, el("b", {}, `${t({channel: "channels", contact: "contacts", zone: "zones", station: "stations"}[p.table])} ${titleOf(p.table, p.n)}`), " ", t(p.key, p.more))))),
  [[t("cancel"), null, "ghost"], ...(stop ? [] : [[t("writeAnyway"), true, "primary"]])]);
}
/* One line that says what a record is */
function brief(table, o) {
  if (o === undefined) return t("deleted");
  if (table === "settings") return String(o);
  if (table === "channel") return `${o.name} ${LABEL[o.mode]} ${mhz(o.rx_hz)} / ${mhz(o.tx_hz)} ${details(o)}`;
  if (table === "contact") return contactLabel(o);
  if (table === "zone") return `${o.name}: ${o.channels.join(", ")}`;
  return Object.values(o).filter(v => v && typeof v !== "object").join(" ");
}
async function settle(m) {                                  // the conflicts, one by one or all; false: cancelled
  const takes = m.conflicts.map(() => false), body = el("tbody");
  const what = c => c.table === "settings" ? (known({light_s: "light", station: "inUse", language: "radioLanguage", utc_15min: "timeZone", gps: "gpsTime", place: "place"}[c.n] ?? c.n) ? t({light_s: "light", station: "inUse", language: "radioLanguage", utc_15min: "timeZone", gps: "gpsTime", place: "place"}[c.n] ?? c.n) : c.n) : `${t({channel: "channels", contact: "contacts", zone: "zones", station: "stations", aprs: "aprs", broadcast: "broadcast"}[c.table] ?? c.table)} ${c.n}`;
  const draw = () => body.replaceChildren(...m.conflicts.map((c, i) => el("tr", {}, el("td", {}, what(c)), [false, true].map(r => el("td", {}, el("label", {class: "check"}, el("input", {type: "radio", name: "c" + i, checked: takes[i] === r, onchange: () => { takes[i] = r; }}), brief(c.table, r ? c.radio : c.mine)))))));
  draw();
  const go = await dialog(t("conflicts"), el("div", {}, el("p", {class: "text"}, t("conflictsText")), el("div", {class: "choices"}, button(t("allHere"), null, () => { takes.fill(false); draw(); }), button(t("allRadio"), null, () => { takes.fill(true); draw(); })),
    el("div", {class: "pick-list"}, el("table", {class: "grid"}, el("thead", {}, el("tr", {}, el("th"), el("th", {}, t("here")), el("th", {}, t("onRadio")))), body))), [[t("cancel"), null, "ghost"], [t("write"), true, "primary"]]);
  if (go) m.conflicts.forEach((c, i) => Model.choose(m.cp, c, takes[i]));
  return !!go;
}
async function writeRadio() {
  if (busy || !await problems()) return;
  await work("reading", async () => {
    const pages = await link.readAll((a, b) => progress(a, 2 * b)), radio = Model.fromPages(pages);
    let cp, took = 0;
    if (App.base) {
      const m = Model.merge(App.base, App.cp, radio);
      if (m.conflicts.length && !await settle(m)) return;
      cp = m.cp; took = m.taken.length;
    } else {
      if (!Model.isEmpty(radio) && !await ask(t("overRadio"), t("overRadioText", ...counts(radio)), t("replace"), "danger")) return;
      cp = Model.fill(App.cp, radio);
    }
    const list = Model.changedPages(cp, pages);
    const done = () => { const kept = unsaved().file ? null : 1; keptRadio = Model.toFile(cp); if (kept && !took) keptFile = keptRadio; show(cp, Model.copy(cp)); };
    if (!list.length && !partial(pages)) { done(); toast(t("nothingToWrite")); return; }
    $("status").textContent = t("writing");
    try { await link.writeAll(list, (a, b) => progress(b + a, 2 * b)); }
    catch (e) { await dialog(t("write"), el("p", {class: "text"}, t("writeBroken", why(e))), [[t("ok"), true, "primary"]]); return; }
    done();
    toast(t("writeDone", list.length) + (took ? "\n" + t("tookFromRadio", took) : ""), 6000);
  });
}

/* ---- start ---- */
for (const b of document.querySelectorAll("[data-icon]")) b.prepend(icon(b.dataset.icon));
$("new").onclick = newOne; $("open").onclick = () => $("file").click(); $("save").onclick = saveFile; $("csv").onclick = csvDialog;
$("file").onchange = e => { const f = e.target.files[0]; e.target.value = ""; if (f) openFile(f); };
$("connect").onclick = connect; $("read").onclick = readRadio; $("write").onclick = writeRadio;
$("language").onchange = e => { language = LANGUAGES.find(l => l.code === e.target.value); saved("lang", language.code); texts(); };
window.addEventListener("beforeunload", e => { if (busy || risk()) e.preventDefault(); });
window.addEventListener("dragover", e => e.preventDefault());
window.addEventListener("drop", e => { e.preventDefault(); const l = [...e.dataTransfer.files]; if (!busy && l.length) openAny(l); });
document.addEventListener("keydown", e => { if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "s") { e.preventDefault(); document.activeElement?.blur(); saveFile(); } });
keptFile = say();
texts();
