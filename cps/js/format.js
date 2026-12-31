/* Made by tools/codeplug/gen.py from schema.json and codec.js. Do not edit. */
const CP_FORMAT = {"version":1,"base":65536,"sectors":64,"pages":46,"enums":{"mode":["none","nfm","fm","dmr",null,"p25","ysf","nxdn48","nxdn96","dstar","m17","am","usb","lsb"],"step":["default","2.5","5","6.25","10","12.5","20","25","50","100","0.01","0.1","1"],"contact_kind":["empty","group","private","all","callsign"],"admit":["default","always","free","colour"],"path":["default","repeater","direct","direct_slots"],"ysf_width":["default","narrow","wide"],"reflector_kind":["empty","dstar_repeater","dstar_reflector","ysf_reflector","m17_reflector"],"band":["empty","fm","am","usb","lsb"],"off_on":["default","off","on"]},"tables":[{"id":1,"name":"channel","size":64,"count":1000,"fields":[{"name":"name","type":"text","n":24,"at":0},{"name":"rx_hz","type":"u32","at":24},{"name":"tx_hz","type":"u32","at":28},{"name":"mode","type":"u8","enum":"mode","at":32},{"name":"power","type":"u8","at":33},{"name":"flags","type":"u16","bits":["rx_only","scan_skip","busy_lock","vox"],"at":34},{"name":"step","type":"u8","enum":"step","at":36},{"name":"squelch","type":"u8","bias":1,"at":37},{"name":"tot_15s","type":"u8","at":38},{"name":"station","type":"u8","ref":"station","at":39},{"name":"rx_tone","type":"tone","at":40},{"name":"tx_tone","type":"tone","at":42},{"name":"contact","type":"u16","ref":"contact","at":44},{"name":"rx_group","type":"u8","ref":"rx_group","at":46},{"name":"scan_list","type":"u8","ref":"scan_list","at":47},{"name":"own","type":"variant","by":"mode","of":{"fm":{"modes":["nfm","fm"],"fields":[{"name":"tail","type":"u8","enum":"off_on","at":0}]},"dmr":{"modes":["dmr"],"fields":[{"name":"colour","type":"u8","bias":1,"at":0},{"name":"slot","type":"u8","at":1},{"name":"admit","type":"u8","enum":"admit","at":2},{"name":"path","type":"u8","enum":"path","at":3}]},"p25":{"modes":["p25"],"fields":[{"name":"nac","type":"u16","bias":1,"at":0}]},"ysf":{"modes":["ysf"],"fields":[{"name":"dgid_rx","type":"u8","at":0},{"name":"dgid_tx","type":"u8","at":1},{"name":"width","type":"u8","enum":"ysf_width","at":2},{"name":"reflector","type":"u8","ref":"reflector","at":3}]},"nxdn":{"modes":["nxdn48","nxdn96"],"fields":[{"name":"ran","type":"u8","bias":1,"at":0}]},"dstar":{"modes":["dstar"],"fields":[{"name":"reflector","type":"u8","ref":"reflector","at":0},{"name":"path","type":"u8","enum":"path","at":1}]},"m17":{"modes":["m17"],"fields":[{"name":"can","type":"u8","bias":1,"at":0},{"name":"reflector","type":"u8","ref":"reflector","at":1}]}},"n":12,"at":48},{"name":"spare","type":"raw","n":4,"at":60}],"per_page":63,"pages":16,"first":0},{"id":2,"name":"contact","size":48,"count":1000,"fields":[{"name":"name","type":"text","n":24,"at":0},{"name":"call","type":"text","n":12,"at":24},{"name":"number","type":"u32","at":36},{"name":"kind","type":"u8","enum":"contact_kind","at":40},{"name":"slot","type":"u8","at":41},{"name":"modes","type":"u16","bits":"mode","at":42},{"name":"spare","type":"raw","n":4,"at":44}],"per_page":85,"pages":12,"first":16},{"id":3,"name":"zone","size":224,"count":128,"fields":[{"name":"name","type":"text","n":24,"at":0},{"name":"channels","type":"u16","ref":"channel","n":96,"at":24},{"name":"spare","type":"raw","n":8,"at":216}],"per_page":18,"pages":8,"first":28},{"id":4,"name":"rx_group","size":96,"count":80,"fields":[{"name":"name","type":"text","n":24,"at":0},{"name":"contacts","type":"u16","ref":"contact","n":32,"at":24},{"name":"spare","type":"raw","n":8,"at":88}],"per_page":42,"pages":2,"first":36},{"id":5,"name":"scan_list","size":96,"count":40,"fields":[{"name":"name","type":"text","n":24,"at":0},{"name":"channels","type":"u16","ref":"channel","n":32,"at":24},{"name":"priority","type":"u16","ref":"channel","at":88},{"name":"hold_100ms","type":"u8","at":90},{"name":"spare","type":"raw","n":5,"at":91}],"per_page":42,"pages":1,"first":38},{"id":6,"name":"station","size":64,"count":8,"fields":[{"name":"name","type":"text","n":24,"at":0},{"name":"call","type":"text","n":12,"at":24},{"name":"dmr_id","type":"u32","at":36},{"name":"nxdn_id","type":"u16","at":40},{"name":"ssid","type":"u8","at":42},{"name":"spare1","type":"raw","n":1,"at":43},{"name":"suffix","type":"text","n":4,"at":44},{"name":"spare","type":"raw","n":16,"at":48}],"per_page":63,"pages":1,"first":39},{"id":7,"name":"reflector","size":48,"count":120,"fields":[{"name":"name","type":"text","n":24,"at":0},{"name":"call","type":"text","n":12,"at":24},{"name":"kind","type":"u8","enum":"reflector_kind","at":36},{"name":"module","type":"text","n":1,"at":37},{"name":"spare","type":"raw","n":10,"at":38}],"per_page":85,"pages":2,"first":40},{"id":8,"name":"aprs","size":64,"count":8,"fields":[{"name":"name","type":"text","n":24,"at":0},{"name":"hz","type":"u32","at":24},{"name":"path","type":"text","n":24,"at":28},{"name":"symbol","type":"text","n":2,"at":52},{"name":"interval_s","type":"u16","at":54},{"name":"station","type":"u8","ref":"station","at":56},{"name":"spare","type":"raw","n":7,"at":57}],"per_page":63,"pages":1,"first":42},{"id":9,"name":"broadcast","size":32,"count":100,"fields":[{"name":"name","type":"text","n":24,"at":0},{"name":"hz","type":"u32","at":24},{"name":"band","type":"u8","enum":"band","at":28},{"name":"spare","type":"raw","n":3,"at":29}],"per_page":127,"pages":1,"first":43},{"id":10,"name":"message","size":128,"count":30,"fields":[{"name":"text","type":"text","n":128,"at":0}],"per_page":31,"pages":1,"first":44}],"settings":{"id":11,"keys":[{"key":1,"name":"volume","type":"u8"},{"key":2,"name":"light_s","type":"u8"},{"key":3,"name":"brightness","type":"u8"},{"key":4,"name":"beep","type":"u8"},{"key":5,"name":"language","type":"text","n":8},{"key":6,"name":"squelch","type":"u8"},{"key":7,"name":"tot_15s","type":"u8"},{"key":8,"name":"power","type":"u8"},{"key":9,"name":"step","type":"u8"},{"key":10,"name":"station","type":"u8"},{"key":11,"name":"vox","type":"u8"},{"key":12,"name":"mic_gain","type":"u8"},{"key":13,"name":"keys","type":"raw","n":32},{"key":14,"name":"colours","type":"raw","n":24},{"key":15,"name":"aprs","type":"u8"},{"key":16,"name":"muted","type":"u8"},{"key":17,"name":"moved","type":"u8"},{"key":18,"name":"writing","type":"u8"},{"key":19,"name":"utc_15min","type":"u8"},{"key":20,"name":"gps","type":"u8"},{"key":21,"name":"place","type":"raw","n":8},{"key":22,"name":"radio_hz","type":"u32"},{"key":23,"name":"radio_bands","type":"raw","n":88}],"first":45}};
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
