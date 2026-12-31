/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The interface's language, and small helpers for the page (from the OpenDMR CPS). */
const $ = id => document.getElementById(id);
const saved = (key, value) => { try { if (value === undefined) return localStorage.getItem(key); localStorage.setItem(key, value); } catch (e) { /* a private window */ } return null; };

/* A language is one file, languages/CODE.json: what the radio says (strings) and what this software says (cps). English and
   Chinese are in texts.js; others come from a folder that the user chooses, and the browser keeps them. */
const isLanguage = j => j?.format === 1 && /^[a-z]{2,3}(-\w{2,3})?$/i.test(j.code ?? "") && j.code.length < 8 && [["name", 23], ["english_name", 15]].every(([k, n]) => typeof j[k] === "string" && j[k] && new TextEncoder().encode(j[k]).length <= n) && ["strings", "cps"].every(k => j[k] === undefined || j[k] && typeof j[k] === "object" && !Array.isArray(j[k])) && !!(j.strings || j.cps);
const LANGUAGES = [...CP_LANGUAGES], builtIn = code => CP_LANGUAGES.some(l => l.code === code);
try { LANGUAGES.push(...JSON.parse(saved("languages") ?? "[]").filter(j => isLanguage(j) && !builtIn(j.code))); } catch (e) { /* not ours */ }
function putLanguage(j, away = false) {                     // in the place of the one with its code, or away with it
  const i = LANGUAGES.findIndex(l => l.code === j.code);
  if (away) LANGUAGES.splice(i, 1); else if (i < 0) LANGUAGES.push(j); else LANGUAGES[i] = j;
  if (language.code === j.code) language = away ? LANGUAGES[0] : j;
  saved("languages", JSON.stringify(LANGUAGES.filter(l => !builtIn(l.code))));
}

let language = LANGUAGES.find(l => l.cps && l.code === saved("lang")) ?? (navigator.languages ?? ["en"]).map(w => LANGUAGES.find(l => l.cps && l.code === w.toLowerCase().split("-")[0])).find(l => l) ?? LANGUAGES[0];
const t = (key, ...more) => String(language.cps?.[key] ?? LANGUAGES[0].cps[key] ?? key).replace(/\{(\d)\}/g, (_, i) => more[i] ?? "");
const known = key => key in LANGUAGES[0].cps;

const ICONS = {
  new: "M6 3h8l4 4v14H6z M14 3v4h4 M12 11v6 M9 14h6", open: "M3 7h6l2 2h10v10H3z M3 7V5h6", save: "M5 3h11l3 3v15H5z M8 3v5h7V3 M8 21v-7h8v7",
  plug: "M9 3v5 M15 3v5 M6 8h12v3a6 6 0 0 1-12 0z M12 17v4", download: "M12 4v11 M7 10l5 5 5-5 M5 20h14", upload: "M12 20V9 M7 14l5-5 5 5 M5 4h14",
  channel: "M4 6h16 M4 12h16 M4 18h16 M8 4v4 M14 10v4 M10 16v4", zone: "M12 3l9 5-9 5-9-5z M3 13l9 5 9-5", contact: "M9 11a3.5 3.5 0 1 0 0-7a3.5 3.5 0 1 0 0 7 M2 20c.8-3.4 3.4-5 7-5s6.2 1.6 7 5 M16 4.5a3.5 3.5 0 0 1 0 6.5 M18 15c2 .6 3.4 2.2 4 5",
  station: "M12 12a4 4 0 1 0 0-8a4 4 0 1 0 0 8 M4 21c1-4 4-6 8-6s7 2 8 6", settings: "M4 6h10 M18 6h2 M16 4v4 M4 12h4 M12 12h8 M10 10v4 M4 18h12 M20 18h0 M18 16v4",
  plus: "M12 5v14 M5 12h14", trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13", search: "M11 18a7 7 0 1 0 0-14a7 7 0 1 0 0 14 M16 16l5 5", x: "M6 6l12 12 M18 6L6 18",
  table: "M4 5h16v14H4z M4 10h16 M4 15h16 M10 5v14", ids: "M4 5h16v14H4z M9 12a2 2 0 1 0 0-4a2 2 0 1 0 0 4 M6 16c.5-1.7 1.6-2.4 3-2.4s2.5.7 3 2.4 M14 9h4 M14 13h4", languages: "M12 21a9 9 0 1 0 0-18a9 9 0 1 0 0 18 M3 12h18 M12 3c3.5 3 3.5 15 0 18 M12 3c-3.5 3-3.5 15 0 18",
  firmware: "M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4", backup: "M4 5h16v5H4z M4 14h16v5H4z M7 7.5h1 M7 16.5h1",
  aprs: "M12 21s7-6.5 7-12a7 7 0 1 0-14 0c0 5.5 7 12 7 12z M12 11.5a2.5 2.5 0 1 0 0-5a2.5 2.5 0 1 0 0 5", broadcast: "M3 9h18v11H3z M6 9l11-5 M8 17a2.5 2.5 0 1 0 0-5a2.5 2.5 0 1 0 0 5 M14 12.5h4 M14 16.5h4",
  sats: "M9 11l4-4 4 4-4 4z M10 10L5 5l3-3 5 5 M16 12l5 5-3 3-5-5 M4 14a7 7 0 0 0 6 6 M4 18a3 3 0 0 0 2 2",
  up: "M12 19V5 M6 11l6-6 6 6", down: "M12 5v14 M6 13l6 6 6-6", copy: "M8 8h12v12H8z M4 16V4h12",
};
function icon(name) {
  const ns = "http://www.w3.org/2000/svg", s = document.createElementNS(ns, "svg"), p = document.createElementNS(ns, "path");
  s.setAttribute("viewBox", "0 0 24 24"); s.setAttribute("class", "icon"); s.setAttribute("aria-hidden", "true"); p.setAttribute("d", ICONS[name] ?? "");
  s.append(p);
  return s;
}
function el(tag, props = {}, ...children) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (v === undefined || v === null || v === false) continue;
    if (k === "class") e.className = v;
    else if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
    else if (k in e && k !== "list") e[k] = v;
    else e.setAttribute(k, v === true ? "" : v);
  }
  for (const c of children.flat(3)) if (c !== null && c !== undefined && c !== false) e.append(c instanceof Node ? c : String(c));
  return e;
}
const button = (label, iconName, onclick, cls = "") => el("button", {class: cls, onclick}, iconName ? icon(iconName) : null, el("span", {}, label));
const iconButton = (iconName, title, onclick, cls = "") => el("button", {class: "ghost icon-only " + cls, title, "aria-label": title, onclick}, icon(iconName));

function toast(text, ms = 4000) {
  const b = $("toast");
  b.textContent = text; b.hidden = false;
  clearTimeout(toast.timer);
  toast.timer = setTimeout(() => { b.hidden = true; }, ms);
}
/* Buttons: [label, value, class]; gives the value of the one pressed, null when it is closed. */
function dialog(title, body, buttons) {
  return new Promise(done => {
    let value = null;
    const d = el("dialog", {class: "dialog"}, el("h3", {}, title), body, el("div", {class: "dialog-actions"}, buttons.map(([label, v, cls]) => el("button", {class: cls ?? "", onclick: () => { value = v; d.close(); }}, label))));
    d.finish = v => { value = v; d.close(); };
    d.addEventListener("close", () => { d.remove(); done(value); });
    document.body.append(d);
    d.showModal();
  });
}
const ask = (title, text, yes, cls = "primary") => dialog(title, el("p", {class: "text"}, text), [[t("cancel"), null, "ghost"], [yes, true, cls]]);

/* ---- fields ---- */
const field = (label, control, wide = false) => el("div", {class: "field" + (wide ? " wide" : "")}, el("label", {}, label), control);
function select(options, value, onChange) {                 // [[value, label], ...]; the value given back is the one of the list
  const s = el("select", {}, options.map(([v, label]) => el("option", {value: String(v), selected: String(v) === String(value)}, label)));
  s.addEventListener("change", () => onChange(options[s.selectedIndex][0]));
  return s;
}
function check(label, value, onChange) {
  const c = el("input", {type: "checkbox", checked: value});
  c.addEventListener("change", () => onChange(c.checked));
  return el("label", {class: "check"}, c, label);
}
/* parse gives null for what cannot be: then the field turns red and the old value stays. */
function input(value, onChange, parse, format = v => v, props = {}) {
  const i = el("input", {value: format(value), spellcheck: false, autocomplete: "off", ...props});
  i.addEventListener("change", () => {
    const v = parse(i.value.trim());
    i.classList.toggle("invalid", v === null);
    if (v === null) { toast(t("badValue")); return; }
    i.value = format(v);
    onChange(v);
  });
  return i;
}
const cut = (s, bytes) => { let out = "", n = 0; for (const c of s) { n += new TextEncoder().encode(c).length; if (n > bytes) break; out += c; } return out; };
function nameInput(value, onChange, bytes = 24, change = s => s) {
  const i = input(value, onChange, s => cut(change(s), bytes));
  const look = () => { const odd = Model.strange(i.value); i.classList.toggle("odd", !!odd); i.title = odd ? t("noGlyph", odd) : ""; };
  i.addEventListener("input", look); i.addEventListener("change", look); look();
  return i;
}
const whole = (lo, hi) => s => /^\d+$/.test(s) && +s >= lo && +s <= hi ? +s : null;
const mhz = hz => (hz / 1e6).toFixed(5);
const parseMhz = (lo, hi) => s => { const v = /^\d{1,3}([.,]\d{0,6})?$/.test(s) ? Math.round(parseFloat(s.replace(",", ".")) * 1e6) : NaN; return v >= lo && v <= hi ? v : null; };
function searchBox(value, onInput) {
  const i = el("input", {type: "search", placeholder: t("filter"), "aria-label": t("filter"), value});
  i.addEventListener("input", () => onInput(i.value.trim().toLowerCase()));
  return el("label", {class: "search"}, icon("search"), i);
}
