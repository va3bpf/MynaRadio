/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* A new firmware, as tools/radio.py does it: our flashing program (src/flasher, in flasher.js) goes into the radio's RAM and
   writes it; where there is no firmware that takes it, the stock bootloader does. Neither ever writes the bootloader. */
const Firmware = (() => {
  const BASE = 0x08003000, MOST = 0x7D000, TAG = "RT-950      ", latin = b => new TextDecoder("latin1").decode(b);
  /* .btf: the first KB, a KB of zeros (no encryption), the rest; or the image itself. Throws "notFirmware". */
  function open(b) {
    const tag = at => latin(b.subarray(at, at + 12)) === TAG, raw = tag(0x7E0);
    const image = raw ? b : b.length > 0x800 && b.subarray(0x400, 0x800).every(x => !x) ? join(b.subarray(0, 0x400), b.subarray(0x800)) : null;
    if (!image || image.length < 0x1000) throw new Error("notFirmware");
    const d = new DataView(image.buffer, image.byteOffset), sp = d.getUint32(0, true), start = d.getUint32(4, true), all = latin(image);
    if ((sp & 0x2FFE0000) !== 0x20000000 || !(start & 1) || start < BASE || start >= BASE + image.length || image.length > MOST + 1023) throw new Error("notFirmware");
    if ([0x3E0, 0x7E0].some(at => all.slice(at, at + 12) !== TAG) || !all.includes("@@BT9000-RESET@@")) throw new Error("notFirmware");
    return {image, version: /[0-9a-z]{5,7} \d{4}-\d{6}/.exec(all)?.[0] ?? ""};
  }
  const join = (...parts) => { const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0)); let at = 0; for (const p of parts) { out.set(p, at); at += p.length; } return out; };
  const padded = (b, size, fill) => { const out = new Uint8Array(Math.ceil(b.length / size) * size).fill(fill); out.set(b); return out; };
  const sleep = ms => new Promise(r => setTimeout(r, ms)), numbers = (...list) => { const b = new Uint8Array(4 * list.length), d = new DataView(b.buffer); list.forEach((v, i) => d.setUint32(4 * i, v, true)); return b; };

  class Frames {                                            // what comes in, looked through for answers
    constructor(link) { this.link = link; this.buf = new Uint8Array(0); }
    clear() { this.buf = new Uint8Array(0); this.link.chunks = []; this.link.length = 0; }
    async find(ms, first, length, good) {                   // the next frame, null when none came in time
      const end = performance.now() + ms;
      for (;;) {
        if (this.link.length) this.buf = join(this.buf, this.link.take(this.link.length));
        for (let i = this.buf.indexOf(first); i >= 0 && this.buf.length >= i + length; i = this.buf.indexOf(first, i + 1)) { const f = this.buf.slice(i, i + length); if (good(f)) { this.buf = this.buf.slice(i + length); return f; } }
        try { await this.link.more(end); } catch (e) { if (e.message !== "noAnswer") throw e; return null; }
      }
    }
  }

  /* ---- ours, in the RAM ---- */
  class Ours extends Frames {
    static PAGE = 2048;
    send(cmd, index = 0, data = new Uint8Array(0)) {
      const head = Uint8Array.of(0xA5, 0x46, cmd.charCodeAt(0), 0, index & 255, index >> 8, data.length & 255, data.length >> 8);
      return this.link.write(join(head, data, numbers(CP.crc32(head, data))));
    }
    async answer(ms) { const f = await this.find(ms, 0x5A, 10, f => f[1] === 0x46 && CP.crc32(f.subarray(0, 6)) === new DataView(f.buffer).getUint32(6, true)); return f && {cmd: String.fromCharCode(f[2]), result: f[3], index: f[4] | f[5] << 8}; }
    async ask(cmd, data, ms = 1000, tries = 3) {
      for (let i = 0; i < tries; i++) {
        await this.send(cmd, 0, data);
        for (let a; (a = await this.answer(ms)); ) { if (a.cmd !== cmd) continue; if (a.result === 1) break; if (a.result) throw new Error("flashWrite"); return true; }
      }
      return false;
    }
    async start(baud) {                                     // false: neither it nor our firmware is there
      const link = this.link;
      await link.reopen(Link.REST); this.clear();
      if (await this.ask("H", undefined, 200, 2)) return true;      // after a broken session it runs already
      let up = false;
      for (let i = 0; i < 3 && !up; i++) up = await link.command("ping", {timeout: 400}).then(() => true, () => false);
      if (!up) return false;
      await link.rate(baud);
      const program = Uint8Array.from(atob(CP_FLASHER), c => c.charCodeAt(0));
      this.clear();
      await link.write(new TextEncoder().encode(`\n${++link.seq} ramrun ${program.length} 0x${CP.crc32(program).toString(16)}\n`));
      const end = performance.now() + 3000;
      let s;
      do { s = await link.line(end); if (/^=\d+ /.test(s)) return false; } while (s !== "=ramrun");      // an older firmware
      if ((await link.exact(1, 3000))[0] !== 6) throw new Error("damaged");
      await link.write(program);
      for (let a; (a = await this.answer(3000)); ) if (a.cmd === "!") return true;
      throw new Error("noAnswer");
    }
    /* All pages but the first, then that one: until then the radio has no firmware, only its bootloader. */
    async run(image, version, progress) {
      const size = Ours.PAGE, img = padded(image, size, 0xFF), n = img.length / size, page = i => img.subarray(i * size, (i + 1) * size), name = new Uint8Array(32);
      name.set(new TextEncoder().encode(version).slice(0, 31));
      if (!await this.ask("S", join(Uint8Array.of(n & 255, n >> 8, 0, 0), numbers(CP.crc32(img.subarray(size))), name), 3000)) throw new Error("noAnswer");
      let todo = Array.from({length: n - 1}, (_, i) => i + 1), flying = [], bad = 0, done = 0;
      while (todo.length || flying.length) {
        while (todo.length && flying.length < 2) { flying.push(todo[0]); await this.send("P", todo[0], page(todo.shift())); }
        const a = await this.answer(500);
        if (a?.cmd === "P" && !a.result) { if (flying.includes(a.index)) { flying = flying.filter(i => i !== a.index); progress(++done, n); } continue; }
        if (a?.result > 1) throw new Error("flashWrite");
        if (++bad > 4 + done / 10) throw new Error("damaged");
        await sleep(100); this.clear();
        todo = [...flying, ...todo]; flying = [];
      }
      for (let i = 0; ; i++) {
        await this.send("P", 0, page(0));
        const a = await this.answer(3000);
        if (a && !a.result) break;
        if (a?.result > 1 || i === 2) throw new Error("flashWrite");
      }
      if (!await this.ask("E", undefined, 3000)) throw new Error("noAnswer");
      progress(n, n);
    }
  }

  /* ---- the stock bootloader: it listens for 200 ms after the radio is switched on ---- */
  const crc16 = b => { let c = 0; for (const x of b) { c ^= x << 8; for (let k = 0; k < 8; k++) c = (c & 0x8000 ? c << 1 ^ 0x1021 : c << 1) & 0xFFFF; } return c; };
  class Stock extends Frames {
    ends = [];
    frame(cmd, seq = 0, data = new Uint8Array(0)) { const b = join(Uint8Array.of(cmd, seq >> 8, seq & 255, data.length >> 8, data.length & 255), data), c = crc16(b); return join(Uint8Array.of(0xAA), b, Uint8Array.of(c >> 8, c & 255, 0x55)); }
    reply(ms) { return this.find(ms, 0xAA, 9, f => f[8] === 0x55 && crc16(f.subarray(1, 6)) === (f[6] << 8 | f[7])); }
    async need(cmd, seq, data) {
      for (let i = 0; i < 3; i++) { this.clear(); await this.link.write(this.frame(cmd, seq, data)); const f = await this.reply(3000); if (f?.[1] === cmd && f[3] !== 0xE1) { if (f[3] !== 6) throw new Error("flashWrite"); return; } }
      throw new Error("noAnswer");
    }
    async run(image, progress, ask) {
      const raw = padded(join(image.subarray(0, 0x400), new Uint8Array(0x400), image.subarray(0x400)), 1024, 0xFF), n = raw.length / 1024, end = performance.now() + 60000, asked = performance.now() + 1500;
      await this.link.reopen(Link.REST); this.clear();
      await this.link.write(new TextEncoder().encode("\n@@BT9000-RESET@@"));
      for (let told = false; ; ) {
        if (performance.now() > end) throw new Error("noAnswer");
        if (!told && performance.now() > asked) { told = true; ask(); }
        await this.link.write(this.frame(0x42));
        if ((await this.reply(50))?.[1] === 0x42) break;
      }
      await sleep(100);
      await this.need(0x0A); await this.need(0x02, 0, raw.slice(0x3E0, 0x400)); await this.need(0x04, 0, Uint8Array.of(n - 1 >> 8, n - 1 & 255));
      for (let i = 0; i < n; i++) { await this.need(0x03, i, raw.slice(1024 * i, 1024 * (i + 1))); progress(i + 1, n); }
      for (let i = 0; i < 3; i++) {                         // it starts the firmware only when it has taken this
        this.clear(); await this.link.write(this.frame(0x45));
        const f = await this.reply(3000);
        this.ends.push(f && f[3]);
        if (f?.[1] === 0x45 && f[3] === 6) return;
      }
    }
  }

  /* ask(): the radio must be switched off and on by hand. The link is at rest and the new firmware answers when this returns. */
  async function write(link, {image, version}, progress, ask) {
    let ours = false;
    for (let i = 0; i < 3 && !ours; i++) {
      const f = new Ours(link);
      try {
        if (!await f.start(i ? Link.REST : Link.FAST)) break;
        await f.run(image, version, progress); ours = true;
      } catch (e) {
        if (e.message === "cableOut" || i === 2) throw e;
        await sleep(6000);                                  // it, or the firmware, goes back to the first rate and waits
      }
    }
    if (!ours) await new Stock(link).run(image, progress, ask);
    await link.reopen(Link.REST);
    for (let i = 0; i < 40; i++) if (await link.command("ping", {timeout: 400}).then(() => true, e => { if (e.message === "cableOut") throw e; return false; })) return;
    throw new Error("noAnswer");
  }
  return {open, write, join, padded, Ours, Stock};
})();
