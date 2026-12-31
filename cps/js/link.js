/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* The radio on the programming cable, by Web Serial (Chrome, Edge): its console, src/app/monitor.c. A command is a line
   "7 page 1 0"; lines come back, "#512 CRC" before that many bytes, and "=7 OK" at the end. */
class Link {
  static REST = 115200; static FAST = 921600;
  static supported() { return "serial" in navigator; }
  constructor() { this.port = null; this.baud = 0; this.seq = Date.now() % 9000; this.chunks = []; this.length = 0; this.lost = null; this.files = []; this.firmware = ""; }
  get connected() { return !!this.port; }

  async plug() {                                            // the port alone: is there a radio, and what runs on it?
    const port = await navigator.serial.requestPort();
    await this.open(port, Link.REST);
    this.port = port;
  }
  async connect() { await this.plug(); await this.hello(); }
  async hello() {
    try {
      let up = false;                                       // after a transfer that was cut off it is at the other rate for 5 s
      for (let i = 0; i < 16 && !up; i++) up = await this.command("ping", {timeout: 400}).then(() => true, () => false);
      if (!up) throw new Error("noAnswer");
      const about = (await this.command("cps").catch(() => { throw new Error("oldFirmware"); }))[0];
      const [protocol, format] = (/^protocol (\d+) format (\d+)/.exec(about ?? "") ?? []).slice(1).map(Number);
      if (!(protocol >= 3)) throw new Error("oldFirmware");
      if (protocol > 3 || format !== CP.format.version) throw new Error("newFirmware");
      const info = await this.command("info");
      const files = await this.command("res").catch(() => []);      // "FONT han14 ADDRESS LENGTH CRC DATE"; a firmware without them
      this.has(files.map(l => l.trim().split(/ +/)).map(([kind, name, at, length, crc, stamp]) => ({kind, name, at: parseInt(at, 16), length: Number(length), crc: parseInt(crc, 16), stamp: Number(stamp)})));
      const now = new Date();                               // its clock; an older firmware has none
      await this.command(`clock ${Math.round(now / 1000)} ${Math.round(-now.getTimezoneOffset() / 15)}`).catch(() => {});
      this.firmware = (info.find(l => l.startsWith("fw ")) ?? "").replace(/^fw \w+ /, "");
    } catch (e) { await this.close(); throw e; }
  }
  has(files) { this.files = files; for (const f in Model.fonts) Model.fonts[f] = files.some(x => x.kind === "FONT" && x.name === f + "14"); }
  async open(port, baud) {
    await port.open({baudRate: baud, bufferSize: 65536});
    try { await port.setSignals({dataTerminalReady: false, requestToSend: false}); } catch (e) { /* the cable has none */ }
    this.baud = baud; this.chunks = []; this.length = 0; this.stopping = false;
    this.reading = this.read(port);
  }
  async shut() {
    this.stopping = true;
    try { await this.reader?.cancel(); } catch (e) { /* it was done */ }
    await this.reading;
  }
  async close() {
    const port = this.port;
    if (!port) return;
    this.port = null;
    await this.shut();
    await port.close().catch(() => {});
  }
  async read(port) {
    while (!this.stopping && port.readable) {
      const reader = this.reader = port.readable.getReader();
      try {
        for (;;) {
          const {value, done} = await reader.read();
          if (done) break;
          this.chunks.push(value); this.length += value.length;
          this.wake?.();
        }
      } catch (e) { /* a break or a framing error: go on with a new reader; the cable is out: readable is null */ }
      finally { reader.releaseLock(); }
      if (!this.stopping) await new Promise(r => setTimeout(r, 10));
    }
    if (!this.stopping && this.port === port) { this.port = null; port.close().catch(() => {}); this.wake?.(); this.lost?.(); }
  }
  async write(bytes) {
    if (!this.port?.writable) throw new Error("cableOut");
    const w = this.port.writable.getWriter();
    try { await w.write(bytes); } catch (e) { throw new Error("cableOut"); } finally { w.releaseLock(); }
  }
  async more(end) {
    const left = end - performance.now();
    if (!this.port) throw new Error("cableOut");
    if (left <= 0) throw new Error("noAnswer");
    await new Promise(r => { const t = setTimeout(r, left); this.wake = () => { clearTimeout(t); r(); }; });
    this.wake = null;
  }
  take(n) {
    const out = new Uint8Array(n);
    for (let at = 0; at < n; ) {
      const c = this.chunks[0], k = Math.min(c.length, n - at);
      out.set(c.subarray(0, k), at); at += k;
      if (k === c.length) this.chunks.shift(); else this.chunks[0] = c.subarray(k);
    }
    this.length -= n;
    return out;
  }
  async exact(n, ms) { const end = performance.now() + ms; while (this.length < n) await this.more(end); return this.take(n); }
  async line(end) {
    for (;;) {
      let at = 0;
      for (const c of this.chunks) { const i = c.indexOf(10); if (i >= 0) return new TextDecoder().decode(this.take(at + i + 1)).replace(/\r?\n$/, ""); at += c.length; }
      await this.more(end);
    }
  }
  /* The lines that came. sink: gets the bytes after "#"; payload: sent when the radio says "#ready". */
  async command(text, {timeout = 2000, sink = null, payload = null} = {}) {
    const seq = ++this.seq, lines = [];
    this.chunks = []; this.length = 0;
    await this.write(new TextEncoder().encode(`\n${seq} ${text}\n`));
    let end = performance.now() + timeout;
    for (;;) {
      const s = await this.line(end);
      if (s.startsWith(`=${seq} `)) { if (s !== `=${seq} OK`) throw new Error(s.slice(`=${seq} `.length)); return lines; }
      const m = sink && /^#(\d+) ([0-9A-F]{8})$/.exec(s);
      if (m) {
        const b = await this.exact(+m[1], timeout);
        if (CP.crc32(b) !== parseInt(m[2], 16)) throw new Error("damaged");
        sink(b);
      } else if (payload && s === "#ready") await this.write(payload);
      else { lines.push(s); continue; }
      end = performance.now() + timeout;
    }
  }
  async reopen(baud) {                                      // our end only
    const port = this.port;
    if (!port) throw new Error("cableOut");
    if (this.baud === baud) return;
    await this.shut();
    await port.close();
    await this.open(port, baud);
  }
  async rate(baud) {
    if (this.baud === baud || !this.port) return;
    await this.command(`baud ${baud}`);
    await this.reopen(baud);
    await new Promise(r => setTimeout(r, 30));
    await this.command("ping", {timeout: 500}).catch(() => this.command("ping", {timeout: 500}));
  }
  /* work(), fast; at rest again after it, whatever happens */
  async fast(work) {
    await this.rate(Link.FAST);
    try { return await work(); }
    finally { if (this.port) await this.rate(Link.REST).catch(() => {}); }
  }
  async again(f) { for (let i = 0; ; i++) try { return await f(); } catch (e) { if (i === 2 || !this.port || e.message === "cableOut") throw e; await new Promise(r => setTimeout(r, 1200)); } }
  page(table, page) {
    return this.again(async () => {
      const parts = [];
      await this.command(`page ${table} ${page}`, {sink: b => parts.push(b)});
      const out = new Uint8Array(parts.reduce((n, b) => n + b.length, 0));
      let at = 0;
      for (const b of parts) { out.set(b, at); at += b.length; }
      if (at !== 4080) throw new Error("damaged");
      return out;
    });
  }
  put({table, page, content}) { return this.again(() => this.command(`put ${table} ${page} 0x${CP.crc32(content).toString(16)}`, {timeout: 4000, payload: content})); }

  /* All pages: {"table.page": content} */
  readAll(progress = () => {}) {
    return this.fast(() => this.pages(progress));
  }
  async pages(progress) {
    const list = Model.pageList(), out = {};
    for (const [i, [t, p]] of list.entries()) { out[t + "." + p] = await this.page(t, p); progress(i + 1, list.length); }
    return out;
  }
  /* The pages of one write, read again before it counts as done. Cut off in between, the radio does not send until a whole write. */
  writeAll(list, progress = () => {}) {
    return this.fast(async () => {
      await this.command("begin", {timeout: 4000});
      for (const [i, p] of list.entries()) { await this.put(p); progress(i + 1, 2 * list.length); }
      for (const [i, p] of list.entries()) {
        const b = await this.page(p.table, p.page);
        if (b.some((x, k) => x !== p.content[k])) throw new Error("damaged");
        progress(list.length + i + 1, 2 * list.length);
      }
      await this.command("end", {timeout: 4000});
    });
  }

  /* ---- the flash itself ---- */
  async dump(from, n, progress = () => {}) {
    const out = new Uint8Array(n);
    for (let at = 0; at < n; at += 65536) {
      await this.again(async () => { let k = at; await this.command(`dump spi ${from + at} ${Math.min(65536, n - at)}`, {sink: b => { out.set(b, k); k += b.length; }}); if (k !== Math.min(n, at + 65536)) throw new Error("damaged"); });
      progress(Math.min(n, at + 65536), n);
    }
    return out;
  }
  async sum(at, n) { return parseInt((await this.command(`sum ${at} ${n}`, {timeout: 10000}))[0], 16); }
  backup(progress) { return this.fast(() => this.dump(0, 0x400000, progress)); }
  /* Fonts, languages, IDs: changes [{kind, name, data}], data null takes one away. While a file is written the directory does not
     name it: cut off, the radio only lacks that one, and the next time goes on from there. KB written; 0: all was there. */
  resources(changes, progress = () => {}) {
    return this.fast(async () => {
      const S = Res.SECTOR, dirs = [];
      for (const i of [0, 1]) dirs.push(Res.openDirectory(await this.dump(Res.DIRECTORY + S * i, S)));
      const live = Res.newest(dirs), plan = Res.plan(live?.files ?? [], changes);
      let turn = live?.turn ?? 0, next = live && live === dirs[0] ? 1 : 0;
      const sector = (at, data) => this.again(() => { const b = data.length === S ? data : Firmware.padded(data, S, 0xFF); return this.command(`res ${at} 0x${CP.crc32(b).toString(16)}`, {timeout: 3000, payload: b}); });
      const name = async files => { await sector(Res.DIRECTORY + S * next, Res.directory(files, ++turn >>> 0)); next ^= 1; await this.command("resload", {timeout: 5000}); };
      if (!plan.put.length && !plan.gone) { this.has(plan.files); return 0; }
      if (plan.put.length) {
        await name(plan.keep);
        const todo = new Map();
        for (const f of plan.put) for (let i = 0; i < f.length; i += S) {      // what is there from a write that was cut off stays: it began with the first sector
          const b = Firmware.padded(f.data.subarray(i, i + S), S, 0xFF), at = Res.where(f.at + i), there = (!i || !todo.has(Res.where(f.at))) && await this.sum(at, S) === CP.crc32(b);
          if (!there) todo.set(at, b);
        }
        for (const b of new Set([...todo.keys()].map(at => at - at % 65536))) if (Array.from({length: 16}, (_, i) => b + S * i).every(at => todo.has(at))) await this.command(`wipe ${b}`, {timeout: 5000});
        let done = 0;
        for (const [at, d] of todo) { await sector(at, d); progress(++done, todo.size); }
        for (const f of plan.put) for (const [at, i, e] of Res.runs(f.at, f.length)) if (await this.sum(at, e - i) !== CP.crc32(f.data.subarray(i, e))) throw new Error("damaged");
        await name(plan.files);
        this.has(plan.files);
        return todo.size * 4 || 4;
      }
      await name(plan.files);
      this.has(plan.files);
      return 4;
    });
  }
}
