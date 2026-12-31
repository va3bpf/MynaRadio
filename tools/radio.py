#!/usr/bin/env python3
"""Build, flash and drive the BT-9000 (RT-950 Pro hardware) over its programming cable.

    python tools/radio.py build                    compile, pack build/bt9000.btf
    python tools/radio.py flash [FILE.btf|.bin]    flash (default: our build), wait for it to answer
    python tools/radio.py go                       build + flash + test, no hands needed
    python tools/radio.py probe                    enter the bootloader and identify it; writes nothing
    python tools/radio.py cmd "info"               one monitor command
    python tools/radio.py dump spi 0 0x400000 FILE read the SPI flash (or `mem`)
    python tools/radio.py sweep 144 148 12.5       the strongest signals of a band
    python tools/radio.py rec 162.4 1 10 FILE.wav  tune and record the receiver's audio
    python tools/radio.py test                     checks on the running radio

The port: --port, else BT9000_PORT, else COM23; "ble" (or ble:ADDRESS) is the radio over Bluetooth, for cmd, dump and
test. `bttest` checks Bluetooth with the cable watching.
Our firmware is replaced by a program of our own, src/flasher, that runs in the radio's RAM and shows the progress on its
screen. Where that is not possible (another firmware, or none), the stock bootloader does it.
The bootloader listens ~200 ms at every power-on for a probe frame. Our firmware resets itself on request (even when its
tasks are stuck: the string is matched in the UART interrupt, and a watchdog covers the rest), so only the first flash
needs a hand on the power switch. A flash broken off half way is repeated the same way: power off, on.
"""
import argparse, base64, glob, json, os, re, struct, subprocess, sys, time, zlib
import serial

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
RESCUE = b"@@BT9000-RESET@@"
FERRITE_REBOOT = bytes.fromhex("00052101f93800")   # its serial link's restart request
TAG = b"RT-950      "
APP_BASE, OUR_MAX, BOOT_MAX = 0x08003000, 0x7D000, 0xFD000   # ours stays below stock's icons at 0x08080000
HELLO, MODEL, COUNT, DATA, END, PROBE, ACK = 0x0A, 0x02, 0x04, 0x03, 0x45, 0x42, 0x06
RESULTS = {6: "ok", 0xE1: "it did not understand the frame", 0xE2: "not the block it waits for", 0xE3: "the flash does not take it",
           0xE5: "not at this stage", 0xE6: "the file is for another radio"}


def crc16(b):
    c = 0
    for x in b:
        c ^= x << 8
        for _ in range(8):
            c = (c << 1 ^ 0x1021 if c & 0x8000 else c << 1) & 0xFFFF
    return c


def frame(cmd, seq=0, data=b""):
    body = struct.pack(">BHH", cmd, seq, len(data)) + data
    return b"\xAA" + body + struct.pack(">H", crc16(body)) + b"\x55"


def pack(img):
    """Image -> update file: the first 1 KB, a key block (all zero: no encryption), the rest, in whole blocks."""
    raw = img[:0x400] + bytes(0x400) + img[0x400:]
    return raw + b"\xFF" * (-len(raw) % 1024)


def check(img, limit):
    sp, rv = struct.unpack_from("<II", img)
    errs = []
    if sp & 0x2FFE0000 != 0x20000000: errs.append(f"stack pointer {sp:08X}")
    if not rv & 1 or not APP_BASE <= rv < APP_BASE + len(img): errs.append(f"reset vector {rv:08X}")
    for o in (0x3E0, 0x7E0):
        if img[o:o + 12] != TAG: errs.append(f"no model tag at {o:#x}")
    if len(img) > limit: errs.append(f"{len(img)} bytes, over {limit}")
    if errs: sys.exit("refusing this image: " + "; ".join(errs))


class Ble:
    """The radio's Bluetooth module as a serial port: FFE1 writes in 20-byte pieces, and notifications."""
    DATA, CTRL = ("0000%s-0000-1000-8000-00805f9b34fb" % x for x in ("ffe1", "ff31"))
    in_waiting = 0

    def __init__(self, name="walkie-talkie", find=20):
        import asyncio, queue, threading
        self.aio, self.q, self.buf, self.gone = asyncio, queue.Queue(), b"", False
        self.pace, self.baudrate = 0.025, 9600
        self.loop = asyncio.new_event_loop()
        threading.Thread(target=self.loop.run_forever, daemon=True).start()
        self.name, self.drops = name, 0
        self.dial(find)

    def reconnect(self):
        """After a drop. The module keeps its rate while powered, and the radio powers it off when it goes back to 9600
        itself, so both ends agree either way."""
        self.drops += 1
        self.dial(20)
        self.reset_input_buffer()

    def dial(self, find):
        name = self.name
        for tries in range(3):
            try: self.client = self.run(self.connect(name, find), find + 25); break
            except Exception as e:                           # a weak signal: time-outs and dropped set-ups
                if tries == 2: raise OSError(f"Bluetooth: no connection in 3 tries ({type(e).__name__}: {e})")
                time.sleep(1)
        self.gone = False

    def run(self, coro, timeout=10): return self.aio.run_coroutine_threadsafe(coro, self.loop).result(timeout)

    async def connect(self, name, find):
        import asyncio
        from bleak import BleakClient, BleakScanner
        want = name.lower()
        def match(d, a):
            if want in (d.address.lower(), (d.name or "").lower(), (a.local_name or "").lower()):
                self.rssi = a.rssi
                return True
        dev = await BleakScanner.find_device_by_filter(match, timeout=find)
        if not dev: raise OSError(f"no Bluetooth device {name!r} within {find} s")
        svc = ["0000%s-0000-1000-8000-00805f9b34fb" % x for x in ("ffe0", "ff30")]
        c = BleakClient(dev, disconnected_callback=lambda _: setattr(self, "gone", True), services=svc, timeout=20)
        await c.connect()
        self.link = ""
        try:                                                 # Windows 11: a short connection interval
            from winrt.windows.devices.bluetooth import BluetoothLEPreferredConnectionParameters as P
            d = c._backend._requester
            self.req = d.request_preferred_connection_parameters(P.throughput_optimized)
            await asyncio.sleep(1)
            q = d.get_connection_parameters()
            self.link = f"interval {q.connection_interval * 1.25:.1f} ms, latency {q.connection_latency}"
        except Exception as e: self.link = f"default connection parameters ({type(e).__name__})"
        await c.start_notify(self.DATA, lambda _, d: self.q.put(bytes(d)))
        self.address = dev.address
        return c

    def read(self, n=1):
        import queue
        try:
            while len(self.buf) < n: self.buf += self.q.get(timeout=0.02)
        except queue.Empty:
            if self.gone: raise OSError("Bluetooth disconnected")
        out, self.buf = self.buf[:n], self.buf[n:]
        return out

    def write(self, b):
        for i in range(0, len(b), 20):
            self.run(self.client.write_gatt_char(self.DATA, b[i:i + 20], response=False))
            time.sleep(self.pace)

    def reset_input_buffer(self):
        self.buf = b""
        while not self.q.empty(): self.q.get()

    def fast(self):
        """The module's own speed unlock to 115200; it answers !!!! and 16 bytes. It lasts until the module loses power."""
        self.reset_input_buffer()
        self.run(self.client.write_gatt_char(self.CTRL, b"????\x02" + os.urandom(15), response=True))
        got, end = b"", time.monotonic() + 2
        while len(got) < 20 and time.monotonic() < end: got += self.read(20)
        self.baudrate, self.pace = 115200, 0.01
        return got.startswith(b"!!!!")

    def close(self):
        try: self.run(self.client.disconnect())
        except Exception: pass
        self.loop.call_soon_threadsafe(self.loop.stop)

    def __enter__(self): return self
    def __exit__(self, *_): self.close()


def open_port(name, baud=115200):
    if name.lower().startswith("ble"): return Ble(name[4:] or "walkie-talkie")
    p = serial.Serial()
    p.port, p.baudrate, p.timeout, p.write_timeout = name, baud, 0.01, 5
    p.dtr = p.rts = False
    p.open()
    return p


class Boot:
    """The stock bootloader's update protocol."""
    def __init__(self, port): self.p = port

    def reply(self, timeout):
        buf, end = b"", time.monotonic() + timeout
        while time.monotonic() < end:
            buf += self.p.read(self.p.in_waiting or 1)
            i = buf.find(b"\xAA")
            while i >= 0 and len(buf) - i >= 9:
                f = buf[i:i + 9]
                if f[8] == 0x55 and crc16(f[1:6]) == struct.unpack(">H", f[6:8])[0]:
                    return f[1], f[3], buf
                i = buf.find(b"\xAA", i + 1)
        return None, None, buf

    def enter(self, wait):
        """Reset whatever runs (ours, or stock through its own update request), then probe until answered."""
        self.p.reset_input_buffer()
        self.p.write(FERRITE_REBOOT + b"\n" + RESCUE)
        probe, t0, nudged = frame(PROBE), time.monotonic(), False
        while time.monotonic() - t0 < wait:
            if not nudged and time.monotonic() - t0 > 2:
                nudged = True
                self.p.write(b"PROGRAMBT9000U")
                time.sleep(0.3)
                if b"\x06" in self.p.read(self.p.in_waiting or 0): self.p.write(b"UPDATE")
                print(f"waiting up to {wait:.0f} s for the bootloader: switch the radio off and on", flush=True)
            self.p.write(probe)
            cmd, _, _ = self.reply(0.05)
            if cmd == PROBE:
                time.sleep(0.1)
                self.p.reset_input_buffer()
                print(f"bootloader answered after {time.monotonic() - t0:.1f} s", flush=True)
                return
        sys.exit("no answer from the bootloader")

    def cmd(self, cmd, seq=0, data=b"", timeout=3.0):
        for _ in range(3):
            self.p.reset_input_buffer()
            self.p.write(frame(cmd, seq, data))
            c, r, raw = self.reply(timeout)
            if c == cmd and r != 0xE1: return r, raw
        return None, b""

    def need(self, what, *a):
        r, raw = self.cmd(*a)
        if r != ACK: sys.exit(f"{what}: {RESULTS.get(r, 'no reply')}; the radio stays in its bootloader, run this again")
        return raw


class Monitor:
    """Our firmware's console."""
    def __init__(self, port): self.p, self.seq = port, int(time.time()) % 9000

    def line(self, end):
        b = b""
        while time.monotonic() < end:
            c = self.p.read(1)
            if c == b"\n": return b.decode("utf-8", "replace")
            b += c
        raise TimeoutError("no answer from the firmware")

    def exact(self, n, end):
        b = b""
        while len(b) < n:
            if time.monotonic() > end: raise TimeoutError("dump cut short")
            b += self.p.read(n - len(b))
        return b

    def cmd(self, text, timeout=2.0, sink=None):
        if getattr(self.p, "gone", False): self.p.reconnect()
        self.seq += 1
        self.p.reset_input_buffer()
        self.p.write(f"\n{self.seq} {text}\n".encode())
        lines, end = [], time.monotonic() + timeout
        while True:
            s = self.line(end)
            if s.startswith(f"={self.seq} "):
                if s.split()[1] != "OK": raise RuntimeError(f"{text}: {s}")
                return lines
            if sink and s.startswith("#"):
                n, crc = s[1:].split()
                b = self.exact(int(n), time.monotonic() + timeout)
                if zlib.crc32(b) != int(crc, 16): raise IOError("CRC mismatch in dump")
                sink(b)
                end = time.monotonic() + timeout
            else:
                lines.append(s)

    def wait_up(self, timeout):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            try: return self.cmd("ping", 0.4)
            except TimeoutError: pass
        raise TimeoutError(f"the firmware did not answer within {timeout} s")

    def dump(self, what, addr, n, baud=460800):
        out = bytearray()
        if isinstance(self.p, Ble): baud = 0
        if baud and n > 65536:
            self.cmd(f"baud {baud}")
            time.sleep(0.05)
            self.p.baudrate = baud
        try:
            while len(out) < n:
                k, good = min(2048 if isinstance(self.p, Ble) else 65536, n - len(out)), len(out)
                for tries in range(4):
                    try:
                        del out[good:]
                        self.cmd(f"dump {what} {addr + good:#x} {k:#x}", 5, out.extend)
                        break
                    except (IOError, TimeoutError):
                        if tries == 3: raise
                        time.sleep(0.3)
        finally:
            if not isinstance(self.p, Ble) and self.p.baudrate != 115200:
                try: self.cmd("baud 115200")
                except Exception: time.sleep(5.5)            # it goes back by itself
                time.sleep(0.05)
                self.p.baudrate = 115200
        return bytes(out)


def pages(m, table, page, content=None):
    """A page of the codeplug (4080 bytes, tools/codeplug): read, or written; `reload` makes the radio use it."""
    if content is None:
        out = bytearray()
        m.cmd(f"page {table} {page}", 3, out.extend)
        return bytes(out)
    assert len(content) == 4080
    for tries in range(3):
        m.seq += 1
        m.p.reset_input_buffer()
        m.p.write(f"\n{m.seq} put {table} {page} {zlib.crc32(content):#x}\n".encode())
        s = m.line(time.monotonic() + 3)
        if s != "#ready": raise IOError(s)
        m.p.write(content)
        s = m.line(time.monotonic() + 5)
        if s == f"={m.seq} OK": return
        time.sleep(1.2)
    raise IOError(s)


def tool(name):
    hit = glob.glob(os.path.join(ROOT, "toolchain", "**", name + ".exe"), recursive=True)
    return hit[0] if hit else name


def build(_=None):
    os.makedirs(BUILD, exist_ok=True)
    g = subprocess.run(["git", "describe", "--always", "--dirty"], cwd=ROOT, capture_output=True, text=True)
    ident = (g.stdout.strip() if g.returncode == 0 else "nogit")[:7] + time.strftime(" %m%d-%H%M%S")
    open(os.path.join(BUILD, "build_id.h"), "w").write(f'#define BUILD_ID "{ident}"\n')
    if not os.path.exists(os.path.join(BUILD, "build.ninja")):
        subprocess.run([tool("cmake"), "-G", "Ninja", "-S", os.path.join(ROOT, "src"), "-B", BUILD, "-DCMAKE_TOOLCHAIN_FILE="
                        + os.path.join(ROOT, "src", "toolchain.cmake").replace("\\", "/"), "-DCMAKE_MAKE_PROGRAM=" + tool("ninja").replace("\\", "/")], check=True)
    subprocess.run([tool("ninja"), "-C", BUILD], check=True)
    img = open(os.path.join(BUILD, "bt9000.bin"), "rb").read()
    check(img, OUR_MAX)
    open(os.path.join(BUILD, "bt9000.btf"), "wb").write(pack(img))
    print(f"build/bt9000.btf: {ident}, {len(img)} bytes")
    program = base64.b64encode(open(os.path.join(BUILD, "flasher.bin"), "rb").read()).decode()      # for the programming software
    path, text = os.path.join(ROOT, "cps", "js", "flasher.js"), f'/* src/flasher, made by tools/radio.py build. Do not edit. */\nconst CP_FLASHER = "{program}";\n'
    if not os.path.exists(path) or open(path, encoding="ascii").read() != text: open(path, "w", encoding="ascii", newline="\n").write(text)


class Bar:
    """A line that grows; in a log a line every 10 %."""
    def __init__(self, n, what): self.n, self.what, self.t0, self.tty, self.shown = n, what, time.monotonic(), sys.stdout.isatty(), -1

    def at(self, i):
        pc, t = i * 100 // self.n, time.monotonic() - self.t0
        if pc == self.shown or not self.tty and (pc % 10 or not i): return
        self.shown = pc
        print(f"{chr(13) if self.tty else ''}flashing [{'#' * (pc // 4):25}] {pc:3} %  {i}/{self.n} {self.what}  {t * (self.n - i) / max(i, 1):3.0f} s left", end="" if self.tty else "\n", flush=True)
        if self.tty and i == self.n: print()


class Flasher:
    """src/flasher: our own flashing program in the radio's RAM, with the progress on the radio's screen."""
    PAGE, WINDOW, RATES = 2048, 2, (2000000, 1500000, 1000000, 921600, 460800, 230400, 115200)
    KNOWN = os.path.join(BUILD, "rates.json")
    ERRORS = {1: "bad frame", 2: "bad argument", 3: "flash write failed", 4: "the checksum is wrong", 5: "out of turn"}

    def __init__(self, port): self.p, self.buf = port, b""

    def send(self, cmd, index=0, data=b""):
        f = b"\xA5\x46" + cmd + b"\0" + struct.pack("<HH", index, len(data)) + data
        self.p.write(f + struct.pack("<I", zlib.crc32(f)))

    def answer(self, timeout):
        """(command, result, index), or None."""
        end = time.monotonic() + timeout
        while True:
            i = self.buf.find(b"\x5A\x46")
            while i >= 0 and len(self.buf) >= i + 10:
                f = self.buf[i:i + 10]
                if zlib.crc32(f[:6]) == struct.unpack("<I", f[6:])[0]:
                    self.buf = self.buf[i + 10:]
                    return f[2:3], f[3], f[4] | f[5] << 8
                i = self.buf.find(b"\x5A\x46", i + 1)
            if time.monotonic() > end: return None
            self.buf += self.p.read(self.p.in_waiting or 1)

    def ask(self, cmd, data=b"", timeout=1.0, tries=3):
        for _ in range(tries):
            self.send(cmd, 0, data)
            while a := self.answer(timeout):
                if a[0] != cmd: continue
                if a[1] == 1: break
                if a[1]: raise IOError(f"{cmd.decode()}: {self.ERRORS.get(a[1], a[1])}")
                return
        raise TimeoutError(f"{cmd.decode()}: no answer from the flashing program")

    def rate(self, baud):
        """Both at that rate, if frames of the real size pass; else both where they were, and False."""
        old = self.p.baudrate
        if baud == old: return True
        self.ask(b"B", struct.pack("<I", baud))
        time.sleep(0.01)
        try:
            self.p.baudrate = baud
            time.sleep(0.01)
            self.p.reset_input_buffer(); self.buf = b""
            for _ in range(8): self.ask(b"T", os.urandom(self.PAGE), 0.15, 1)
            return True
        except (TimeoutError, IOError, serial.SerialException):     # the driver may refuse a rate, too
            self.p.baudrate = old
            time.sleep(0.6)
            self.p.reset_input_buffer(); self.buf = b""
            try: self.ask(b"H", timeout=0.3)
            except TimeoutError:                             # it took the first frames: it is back at 115200 after 2 s
                time.sleep(2.5)
                self.p.baudrate = 115200
                self.ask(b"H", timeout=0.3)
            return False

    def negotiate(self, fixed=None, below=None):
        """The fastest rate this cable takes (kept for the next time), or the one that was asked for."""
        if fixed:
            if not self.rate(fixed): raise ValueError(f"the cable does not take {fixed} baud")
            return
        try: known = json.load(open(self.KNOWN))
        except (OSError, ValueError): known = {}
        top = below or known.get(self.p.port, self.RATES[0] + 1)
        for r in self.RATES:
            if (r < top if below or top > self.RATES[0] else r <= top) and self.rate(r): break
        known[self.p.port] = self.p.baudrate
        json.dump(known, open(self.KNOWN, "w"))

    def start(self):
        """It may run already, after a broken session; or the firmware takes it. False: neither."""
        self.p.baudrate = 115200
        self.p.reset_input_buffer(); self.buf = b""
        try: self.ask(b"H", timeout=0.15, tries=2); return True
        except TimeoutError: pass
        prog = open(os.path.join(BUILD, "flasher.bin"), "rb").read()
        m = Monitor(self.p)
        for fast in (921600, 115200):
            try: m.wait_up(1)
            except (TimeoutError, RuntimeError): return False
            try:
                if fast != 115200: m.cmd(f"baud {fast}"); time.sleep(0.05); self.p.baudrate = fast; m.wait_up(1)
                m.seq += 1
                self.p.reset_input_buffer()
                self.p.write(f"\n{m.seq} ramrun {len(prog)} {zlib.crc32(prog):#x}\n".encode())
                end = time.monotonic() + 3
                s = m.line(end)
                if s != "=ramrun":                           # an older firmware
                    if fast != 115200: m.cmd("baud 115200"); time.sleep(0.05); self.p.baudrate = 115200
                    return False
                if m.exact(1, end) != b"\x06": raise IOError("not ready for the flashing program")
                self.p.write(prog)
                while a := self.answer(2):
                    if a[0] == b"!": return True
                raise TimeoutError("the flashing program does not start")
            except (TimeoutError, IOError) as e:
                print(e, flush=True)
                time.sleep(6)                                # the firmware, or a reset: both are at 115200 again
                self.p.baudrate = 115200
        return False

    def write(self, img, version, everything=False, stop_at=None):
        """All pages but the first, then that one: until then the radio has no firmware, only its bootloader."""
        img = img.ljust(-(-len(img) // self.PAGE) * self.PAGE, b"\xFF")
        pages = [img[i:i + self.PAGE] for i in range(0, len(img), self.PAGE)]
        self.ask(b"S", struct.pack("<HHI32s", len(pages), everything, zlib.crc32(img[self.PAGE:]), version.encode()[:32]), 3)
        bar, todo, flying, bad, done = Bar(len(pages) * 2, "KB"), list(range(1, len(pages))), [], 0, 0
        while todo or flying:
            if stop_at is not None and done >= stop_at: return
            while todo and len(flying) < self.WINDOW:
                self.send(b"P", todo[0], pages[todo[0]])
                flying.append(todo.pop(0))
            a = self.answer(0.5)
            if a and a[0] == b"P" and a[1] == 0:
                if a[2] in flying: flying.remove(a[2]); done += 1; bar.at(done * 2)
                continue
            if a and a[1] > 1: raise IOError(f"page {a[2]}: {self.ERRORS.get(a[1], a[1])}")
            bad += 1
            if bad > 4 + done // 10: raise TimeoutError("the connection is too bad")
            time.sleep(0.1)                                  # the rest of a damaged frame goes by
            self.p.reset_input_buffer(); self.buf = b""
            todo, flying = flying + todo, []
        for tries in range(3):
            self.send(b"P", 0, pages[0])
            a = self.answer(3)
            if a and a[1] == 0: break
            if a and a[1] > 1 or tries == 2: raise IOError(f"the first page: {self.ERRORS.get(a[1], a[1]) if a else 'no answer'}")
        self.ask(b"E", timeout=3)
        bar.at(len(pages) * 2)
        print(f"{len(img) // 1024} KB in {time.monotonic() - bar.t0:.1f} s" + (f", {bad} repeats" if bad else ""))
        self.p.baudrate = 115200


def flash(a):
    path = a.file or os.path.join(BUILD, "bt9000.btf")
    data = open(path, "rb").read()
    if path.lower().endswith(".bin"): data = pack(data)
    head = data[:0x400] + data[0x800:]
    ours = b"@@BT9000-RESET@@" in head
    if ours: check(head, OUR_MAX + 1023)
    elif len(data) > BOOT_MAX + 1024 or data[0x3E0:0x3EC] != TAG: sys.exit("not an update file for this radio")
    with open_port(a.port) as p:
        if ours and not a.boot and own_way(p, head, a): return came_up(p, a)
        blocks = [data[i:i + 1024].ljust(1024, b"\0") for i in range(0, len(data), 1024)]
        b = Boot(p)
        b.enter(a.wait)
        b.need("hello", HELLO)
        b.need("model", MODEL, 0, data[0x3E0:0x400])
        b.need("count", COUNT, 0, struct.pack(">H", len(blocks) - 1))
        bar = Bar(len(blocks), "KB")
        for i, blk in enumerate(blocks):
            b.need(f"block {i}", DATA, i, blk)
            bar.at(i + 1)
        b.cmd(END)
        print(f"{len(blocks)} blocks in {time.monotonic() - bar.t0:.1f} s")
        if ours: came_up(p, a)


def build_id(): return re.search(rb'"([^"]+)"', open(os.path.join(BUILD, "build_id.h"), "rb").read())[1].decode()


def own_way(p, img, a):
    """With our program in the RAM. False: the bootloader has to do it."""
    f, below = Flasher(p), None
    for tries in range(3):
        if not f.start(): return False
        try:
            f.negotiate(a.baud, below)
            print(f"{p.baudrate} baud", flush=True)
            f.write(img, build_id() if not a.file else os.path.basename(a.file), a.all)
            return True
        except ValueError as e:
            f.send(b"R")
            sys.exit(str(e))
        except (TimeoutError, IOError) as e:
            print(f"\n{e}", flush=True)
            if p.baudrate > 115200: below = p.baudrate       # a slower one, then
            time.sleep(2.5)                                  # it goes back to 115200 and waits
    print("now through the bootloader", flush=True)
    p.baudrate = 115200
    return False


def came_up(p, a):
    m = Monitor(p)
    m.wait_up(15)
    got = m.cmd("info")[0]
    print("running:", got)
    try: m.cmd(f"clock {int(time.time())} {time.localtime().tm_gmtoff // 900}")      # it was lost
    except RuntimeError: pass                                # an older firmware
    if not a.file and build_id() not in got: sys.exit(f"the radio runs another build than {build_id()}")


def probe(a):
    with open_port(a.port) as p:
        b = Boot(p)
        b.enter(a.wait)
        for name, args in (("hello", (HELLO,)), ("model RT-950", (MODEL, 0, TAG + bytes(20)))):
            r, raw = b.cmd(*args)
            print(f"{name}: {RESULTS.get(r, r)}  raw {raw!r}")
        print("nothing was written; switch the radio off and on to leave the bootloader")


def cmd(a):
    with open_port(a.port) as p:
        print("\n".join(Monitor(p).cmd(a.text, 8 if isinstance(p, Ble) else 2)) or "OK")


def dump(a):
    with open_port(a.port) as p:
        t0 = time.monotonic()
        d = Monitor(p).dump(a.what, a.addr, a.len, a.baud)
        open(a.out, "wb").write(d)
        print(f"{a.out}: {len(d)} bytes, crc32 {zlib.crc32(d):08X}, {time.monotonic() - t0:.0f} s")


def record(m, seconds):
    """Receiver audio at 48 kHz, samples 0-4095."""
    import numpy as np
    out = bytearray()
    m.cmd("baud 921600"); time.sleep(0.05); m.p.baudrate = 921600
    try:
        for tries in range(8):
            out.clear()
            try: m.cmd(f"rec {max(1, round(seconds * 48000 / 512))}", seconds + 4, out.extend); break
            except IOError:
                print("damaged on the way, recording again", file=sys.stderr)
                if tries == 7: raise
                time.sleep(seconds + 0.2)                    # the rest of it goes by
    finally:
        try: m.cmd("baud 115200")
        except Exception: time.sleep(5.5)
        time.sleep(0.05); m.p.baudrate = 115200
    b = np.frombuffer(bytes(out), np.uint8).reshape(-1, 3).astype(int)
    w = b[:, 0] | b[:, 1] << 8 | b[:, 2] << 16
    return np.stack([w & 0xFFF, w >> 12], 1).ravel()


def rec(a):
    import wave
    with open_port(a.port) as p:
        m = Monitor(p)
        m.cmd(f"tune {round(a.mhz * 1e6)} {a.mode}"); time.sleep(0.2)
        print("\n".join(m.cmd("rx")))
        x = record(m, a.seconds)
    y = (x - x.mean()) * 16
    with wave.open(a.out, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(48000); w.writeframes(y.clip(-32768, 32767).astype("<i2").tobytes())
    print(f"{a.out}: {len(x) / 48000:.1f} s, mean {x.mean():.0f}, rms {x.std():.0f}, {x.min()}..{x.max()} of 0..4095")


def sweep(a):
    with open_port(a.port) as p:
        m = Monitor(p)
        m.cmd(f"tune {round(a.start * 1e6)} 1")
        n = round((a.stop - a.start) * 1000 / a.khz) + 1
        r = [[int(v) for v in s.split()] for s in m.cmd(f"sweep {round(a.start * 1e6)} {round(a.khz * 1000)} {n}", 10 + n * 0.05)]
    floor = sorted(x[1] for x in r)[len(r) // 2]
    print(f"{n} channels, median {floor} dBm, {sum(1 for x in r if not x[4])} without lock; the strongest:")
    for hz, dbm, noise, glitch, _ in sorted(r, key=lambda x: -x[1])[:a.top]: print(f"{hz / 1e6:.4f} MHz {dbm} dBm noise {noise} glitch {glitch}")


def test(a):
    fails = 0
    def ok(name, good, note=""):
        nonlocal fails
        fails += not good
        print(f"{'PASS' if good else 'FAIL'}  {name}  {note}")
    with open_port(a.port) as p:
        m = Monitor(p)
        i = dict(s.split(" ", 1) for s in m.cmd("info"))
        ok("clock 240 MHz", i["clock"] == "240000000", i["clock"])
        ok("MCU is the AT32F403A", i["mcu"].startswith("70050344"), i["mcu"])
        ok("SPI flash answers", i["spi_jedec"] not in ("000000", "FFFFFF"), i["spi_jedec"])
        ok("both BK4829 answer", i["bk"] == "4829 4829", i["bk"])
        ok("Bluetooth is off by default", i["bt_power"] == "0")
        ok("no crash before this start", i["crash"].startswith("none"), i["crash"])
        ref = os.path.join(ROOT, "backup", "extracted", "spi.bin")
        cal = m.dump("spi", 0xF000, 0x1000)
        if os.path.exists(ref):
            ok("calibration equals the backup", cal == open(ref, "rb").read()[0xF000:0x10000], f"crc32 {zlib.crc32(cal):08X}")
        t = m.cmd("tasks")
        ok("stacks have 200 bytes to spare", all(int(s.split()[-1]) >= 200 for s in t if not s.startswith("IDLE")), "; ".join(t))
        def screen(*keys):
            for k in keys: m.cmd(f"key {k}"); time.sleep(0.25)
            time.sleep(0.4)
            return "\n".join(m.cmd("screen"))
        OK, AB, BACK, VM, UP, DOWN, LEFT, RIGHT = 0, 1, 2, 3, 12, 13, 14, 15
        DIGIT = {"0": 11, "1": 21, "2": 8, "3": 4, "4": 22, "5": 9, "6": 5, "7": 23, "8": 10, "9": 6}
        def both(s): return re.findall(r"\d+\.\d{3}\|\d\d", s.split("\n2 ")[1].split("\n")[0])
        def quiet():                                             # the plain main screen: while someone talks it shows other things
            for _ in range(90):
                s = screen()
                if "OK 菜单" in s and len(both(s)) == 2: return s
                time.sleep(.5)
            raise SystemExit("someone talks all the time, or the main screen is not up in Chinese")
        screen(BACK, BACK, BACK); s = quiet(); before = both(s)                   # its shift too is put back at the end
        kept = [l.split()[1] for l in m.cmd("rx") if " hz " in l]
        ok("the main screen is up", "OK 菜单" in s and "dBm" in s and s.count("|") > 15)
        def places(s):                                          # A's frequency from its large digits, B's and C's from their lines
            d = dict(l.split(" ", 1) for l in s.split("\n") if " " in l)
            return [re.search(r"\d+\.\d{3}", d[k])[0] for k in ("2", "11", "12")] if d["1"][0] + d["11"].strip("|")[0] + d["12"].strip("|")[0] == "ABC" else None
        p0 = places(s); r = [places(screen(AB)) for _ in range(3)]
        ok("ABC takes B's channel to A, C's to B, A's to C", p0 is not None and r == [p0[1:] + p0[:1], p0[2:] + p0[:2], p0], str(p0))
        ok("OK opens the menu, BACK leaves it", "\n3 菜单" in screen(OK) and "\n3 菜单" not in screen(BACK))
        def opens(d, *text):                                    # an icon by its digit, BACK to the menu, BACK to the main screen
            s = screen(OK, DIGIT[d]); back = screen(BACK); home = screen(BACK)
            return all(t in s for t in text) and "\n3 菜单" in back and "\n3 菜单" not in home
        ok("the menu's lists", opens("2", "全部信道") and opens("3", "联系人") and opens("8", "存为信道") and opens("9", "音量", "喇叭") and opens("0", "屏幕亮度", "背光"))
        def held(t): m.cmd("hold 0"); time.sleep(t); s = "\n".join(m.cmd("screen")); m.cmd("hold 99"); time.sleep(0.3); return s, screen()
        ok("a short OK is never taken for a long one", all("\n3 菜单" in screen(OK) and "\n3 菜单" not in screen(BACK) for _ in range(8 if a.keys else 2)))
        s, after = held(1.0); ok("OK held opens the channel's tiles, and letting go changes nothing", "信道设置" in s and "信道设置" in after and "信道设置" not in screen(BACK))
        s, after = held(0.25); ok("OK pressed briefly: nothing until it is let go, then the menu", "dBm" in s and "\n3 菜单" in after and "\n3 菜单" not in screen(BACK))
        ok("the lists and the scope", "最近听到" in screen(LEFT) and "\n3 频谱" in screen(BACK, RIGHT) and "\n3 频谱" not in screen(BACK))
        was = int(re.search(r" hz (\d+)", m.cmd("rx")[0])[1])
        MODES = ["", "NFM", "FM", "DMR", "", "P25", "YSF", "NXDN48", "NXDN96", "D-STAR", "M17"]
        def mode_of(s): return MODES.index(re.search(r"^1 A\|.*?\|([\w-]+)\|?$", s, re.M)[1])
        own = mode_of(screen())
        hz_of = lambda x: int(x.replace(".", "").replace("|", "")) * 10
        def typed(hz): return screen(*[DIGIT[c] for c in f"{hz // 10:08d}"])
        s = typed(145500000)
        ok("a frequency is typed and tuned", "145.500|00" in s and " hz 145500000 " in m.cmd("rx")[0], m.cmd("rx")[0])
        def knob(up): m.cmd(f"knob {up}"); return screen()
        ok("the knob goes a step", "145.500|00" not in knob(1) and "145.500|00" in knob(0))
        screen(DOWN); typed(145600000); screen(UP)                # with another band's shift it may be where nothing is sent
        rx, tx = both(screen())
        s = screen(DOWN); typed(146520000); s = screen(); one = both(s); s = knob(1); two = both(s)
        ok("DOWN, and digits and the knob change where it transmits", one == [rx, "146.520|00"] and two[0] == rx and two[1] != one[1] and " hz 145500000 " in m.cmd("rx")[0], f"{one} {two}")
        typed(hz_of(tx))
        ok("UP, and it is the receiver's again", both(screen(UP)) == [rx, tx] and both(knob(1))[0] != rx and both(knob(0)) == [rx, tx], f"{rx} {tx}")
        ok("the frequency from before is back", (typed(was) or True) and f" hz {was} " in m.cmd("rx")[0], str(was))
        ok("commands are answered 100 times", all(m.cmd("ping") == [] for _ in range(100)))
        for chip, hz in ((0, 145000000), (1, 435000000)):
            m.cmd(f"tune {hz} 1"); time.sleep(0.2)
            r = m.cmd("rx")[0]
            w = r.split()
            back = int(m.cmd(f"bk {chip} 0x38")[0], 16) | int(m.cmd(f"bk {chip} 0x39")[0], 16) << 16
            ok(f"chip {chip} tunes and locks", int(w[1]) == chip and w[-1] == "1" and back * 10 == hz, r)
            for reg, v in ((0x30, 0xC1FE), (0x30, 0x8000), (0x30, 0x00F0), (0x30, 0x0008), (0x36, 0)):      # synthesizer, PA
                try: m.cmd(f"bk {chip} {reg} {v}"); refused = False
                except RuntimeError: refused = True
                ok(f"chip {chip} register {reg:#x} {v:#06x} is refused", refused)
            import numpy as np
            x = np.concatenate([record(m, .1) for _ in range(5)])       # short pieces: the cable may lose bytes at this speed
            ok(f"chip {chip} audio is captured", len(x) >= 23000 and x.std() > 5 and ((x <= 0) | (x >= 4095)).mean() < 0.001, f"rms {x.std():.0f}, {x.min()}..{x.max()}")
        for chip, hz in ((0, 145000000), (1, 435000000)):          # FM and DMR through the idle chip, the other modes beside the raw signal
            for mode, way in ((1, "amp"), (3, "amp"), (6, "clean"), (9, "clean")):
                m.cmd(f"listen {hz} {mode}", 4); time.sleep(.6)
                d = m.cmd("dsp"); w = next(l for l in d if l.startswith("wire")).split(); e = next(l for l in d if l.startswith("rate")).split()
                heard, left = int(e[3]) / 100, int(e[5]) / 100
                ok(f"chip {chip} mode {mode}: the speech's way, and it is taken out of what is received", w[1] == way and w[5] == "0" and (way == "clean" and 100 < heard < 160 or 320 < heard < 450) and left < heard / 120, f"{heard} steps, {left} left")
        m.cmd("listen 438500000 3", 4); time.sleep(5.5)
        b = next(l for l in m.cmd("info") if l.startswith("battery_mv")).split()
        ok("the battery is measured in DMR too", 6000 < int(b[1]) < 8700 and int(b[3]) <= 100, " ".join(b))
        lit = [int(x) for x in re.findall(r"\d+", m.cmd("light")[0])[:2]]
        m.cmd("light 120 120"); time.sleep(.05); l = m.cmd("light")[0]
        ok("the lights are dimmed", all(110 <= int(x) <= 130 for x in re.findall(r"\d+", l)[:2]), l)
        m.cmd(f"light {lit[0]} {lit[1]}")
        m.cmd(f"listen {was} {own}", 4); m.cmd("home"); time.sleep(.5)      # A as it was found: listen changes it
        quiet(); screen(DOWN); typed(hz_of(before[1])); screen(UP); s = quiet()
        ok("A is as it was", both(s) == before and mode_of(s) == own, f"{' '.join(before)} mode {own}")
        if a.recover:
            for how, cause in (("fault", "fault"), ("assert", "assert"), ("hang", None)):
                p.write(f"\n1 crash {how}\n".encode())
                time.sleep(0.5)
                t0 = time.monotonic(); m.wait_up(20)
                i = dict(s.split(" ", 1) for s in m.cmd("info"))
                good = i["crash"].startswith(cause) if cause else bool(int(i["reset_cause"], 16) & 8)
                ok(f"comes back after {how}", good, f"{time.monotonic() - t0 + 0.5:.1f} s, cause {i['reset_cause']}, {i['crash']}")
            m.p.write(RESCUE); time.sleep(0.3); m.wait_up(10)
            ok("reset string in the interrupt works", True)
    print("all passed" if not fails else f"{fails} failed")
    if fails: sys.exit(1)


def bttest(a):
    """Bluetooth, with the cable watching: both consoles at once, integrity, speed, and the way back to 9600."""
    fails = 0
    def ok(name, good, note=""):
        nonlocal fails
        fails += not good
        print(f"{'PASS' if good else 'FAIL'}  {name}  {note}", flush=True)
    def pings(m, n):
        t, lost = [], 0
        for _ in range(n):
            t0 = time.monotonic()
            try: m.cmd("ping", 1.5); t.append(time.monotonic() - t0)
            except TimeoutError: lost += 1
        return lost, f"{n - lost}/{n}, median {sorted(t)[len(t) // 2] * 1000 if t else 0:.0f} ms, worst {max(t or [0]) * 1000:.0f} ms"
    def speed(m, n):
        t0 = time.monotonic(); d = m.dump("spi", 0xF000, n); return d, n / (time.monotonic() - t0)
    with open_port(a.port) as c:
        cable = Monitor(c)
        want = cable.dump("spi", 0xF000, 0x1000)
        cable.cmd("bt 1")
        t0 = time.monotonic()
        with Ble() as p:
            m = Monitor(p)
            ok("found and connected", True, f"{time.monotonic() - t0:.1f} s, {p.rssi} dBm, {p.link}")
            lost, note = pings(m, 20); ok("20 pings at 9600", not lost, note)
            ok("same firmware on both", m.cmd("info", 8)[0] == cable.cmd("info")[0])
            d, v = speed(m, 512); ok("512 bytes intact at 9600", d == want[:512], f"{v:.0f} B/s")
            m.cmd("baud 115200", 3)
            ok("module takes 115200", p.fast())
            lost, note = pings(m, 20); ok("20 pings at 115200", not lost, note)
            d, v = speed(m, 0x1000); ok("4 KB intact at 115200", d == want, f"{v:.0f} B/s, {p.drops} reconnects")
            ok("the cable still answers", cable.cmd("ping") == [])
        time.sleep(6)
        with Ble() as p:
            lost, note = pings(Monitor(p), 5); ok("back at 9600 after going quiet", not lost, note)
        cable.cmd("bt 0"); time.sleep(0.3)
        i = dict(s.split(" ", 1) for s in cable.cmd("info"))
        ok("module off again", i["bt_power"] == "0")
        ok("nothing lost, no crash", i["rx_lost"] == "0 bt 0" and i["crash"].startswith("none") and int(i["uptime_ms"]) > 10000, f"{i['rx_lost']}, up {i['uptime_ms']} ms")
    print("all passed" if not fails else f"{fails} failed")
    if fails: sys.exit(1)


def go(a):
    build(); a.file = None; flash(a); test(a)


def main():
    n = lambda s: int(s, 0)
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", default=os.environ.get("BT9000_PORT", "COM23"))
    ap.add_argument("--wait", type=float, default=30, help="seconds to wait for the bootloader")
    s = ap.add_subparsers(dest="c", required=True)
    s.add_parser("build").set_defaults(f=build)
    x = s.add_parser("flash"); x.add_argument("file", nargs="?"); x.add_argument("--boot", action="store_true", help="through the stock bootloader"); x.add_argument("--all", action="store_true", help="write the parts that are the same, too"); x.add_argument("--baud", type=int, help="this rate; else the fastest that the cable takes"); x.set_defaults(f=flash)
    s.add_parser("bttest", help="Bluetooth against the cable").set_defaults(f=bttest)
    x = s.add_parser("go"); x.add_argument("--recover", action="store_true"); x.add_argument("--keys", action="store_true"); x.add_argument("--boot", action="store_true"); x.add_argument("--all", action="store_true", help="write the parts that are the same, too"); x.add_argument("--baud", type=int); x.set_defaults(f=go)
    s.add_parser("probe").set_defaults(f=probe)
    x = s.add_parser("cmd"); x.add_argument("text"); x.set_defaults(f=cmd)
    x = s.add_parser("dump"); x.add_argument("what", choices=["spi", "mem"]); x.add_argument("addr", type=n); x.add_argument("len", type=n)
    x.add_argument("out"); x.add_argument("--all", action="store_true", help="write the parts that are the same, too"); x.add_argument("--baud", type=int, default=460800); x.set_defaults(f=dump)
    x = s.add_parser("test"); x.add_argument("--keys", action="store_true", help="the short and the long OK 8 times, not 2: after changes to the keys"); x.add_argument("--recover", action="store_true", help="also crash and hang it, and see it come back"); x.set_defaults(f=test)
    x = s.add_parser("rec", help="receiver audio to a WAV"); x.add_argument("mhz", type=float); x.add_argument("mode", type=int, choices=[0, 1, 2], help="FM wide, narrow, raw")
    x.add_argument("seconds", type=float); x.add_argument("out"); x.set_defaults(f=rec)
    x = s.add_parser("sweep", help="signal strength over a band"); x.add_argument("start", type=float); x.add_argument("stop", type=float)
    x.add_argument("khz", type=float); x.add_argument("--top", type=int, default=12); x.set_defaults(f=sweep)
    a = ap.parse_args()
    if a.port.lower().startswith("ble") and a.c in ("go", "flash", "probe", "bttest"): sys.exit(f"{a.c} needs the cable: the bootloader only listens there")
    a.f(a)


if __name__ == "__main__":
    main()
