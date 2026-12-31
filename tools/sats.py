#!/usr/bin/env python3
"""The satellites' file for the SPI flash (src/services/orbit.h): frequencies from tools/satellites.json, orbits from celestrak.org.

  python tools/sats.py [--old]      build/res/sats.bin; --old: with the orbits downloaded last
  python tools/res.py write         ... takes it to the radio

The orbits get old: after a week an overhead pass is some 6 degrees off, 10 s. Write them again now and then."""
import calendar, json, math, os, struct, sys, time, urllib.request
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); OUT = os.path.join(ROOT, "build", "res"); TLE = os.path.join(OUT, "amateur.txt")
URL = "https://celestrak.org/NORAD/elements/gp.php?%s&FORMAT=tle"
TURN = 2 * math.pi
MOST = 32


def elements(l1, l2):
    """Two lines of a TLE: what struct sat has between its name and its frequencies."""
    small = lambda s: float(s[0].strip() + "0." + s[1:6].strip() + "e" + s[6:8]) if s.strip() else 0.0
    year = int(l1[18:20]); year += 2000 if year < 57 else 1900
    epoch = calendar.timegm((year, 1, 1, 0, 0, 0)) + (float(l1[20:32]) - 1) * 86400
    slower = float(l1[33:43]) * TURN                         # half of what the motion gains in a day
    i, node, e, w, m = (math.radians(float(l2[8:16])), math.radians(float(l2[17:25])), float("0." + l2[26:33].strip()), math.radians(float(l2[34:42])), math.radians(float(l2[43:51])))
    n = float(l2[52:63]) * TURN; a = (398600.4418 / (n / 86400) ** 2) ** (1 / 3); b = a * math.sqrt(1 - e * e)
    p = 1.5 * 1.08263e-3 * (6378.137 * a / b / b) ** 2 * n
    days = epoch / 86400 + 2440587.5 - 2451545.0
    aries = math.radians((280.46061837 + 360.98564736629 * days) % 360)
    return struct.pack("<If13f", int(epoch), epoch % 1, math.sin(i), math.cos(i), node, e, w, m, n, a, b, -p * math.cos(i), p * (5 * math.cos(i) ** 2 - 1) / 2, -2 * slower / n / 3, aries)


def get(query): return urllib.request.urlopen(urllib.request.Request(URL % query, headers={"User-Agent": "Mozilla/5.0"}), timeout=60).read().decode()


def orbits(old=False):
    """{catalog number: (line 1, line 2)}"""
    os.makedirs(OUT, exist_ok=True)
    if not old or not os.path.exists(TLE):
        text = get("GROUP=amateur")
        assert text.count("\n1 ") > 20, "not celestrak's list"
        open(TLE, "w", newline="\n").write(text.replace("\r\n", "\n"))
    with open(TLE) as f: lines = f.read().splitlines()
    return {int(a[2:7]): (a, b) for a, b in zip(lines, lines[1:]) if a.startswith("1 ") and b.startswith("2 ")}


def build(old=False):
    have, out, now = orbits(old), [], time.time()
    for s in json.load(open(os.path.join(ROOT, "tools", "satellites.json"), encoding="utf-8"))["satellites"]:
        if s["catalog"] not in have: print(f"{s['name']}: no orbit, left out"); continue
        body = elements(*have[s["catalog"]]); age = (now - struct.unpack_from("<I", body)[0]) / 86400
        if age > 14: print(f"{s['name']}: its orbit is {age:.0f} days old")
        ways = b"".join(struct.pack("<IIHH", *(list(s.get(k, [])) + [0] * 4)[:4]) for k in ("voice", "aprs", "other"))
        out.append(s["name"].encode()[:11].ljust(12, b"\0") + body + ways + bytes(4))
        assert len(out[-1]) == 112
    data = struct.pack("<4sBBHII", b"BT9S", 1, len(out), 112, int(now), 0) + b"".join(out[:MOST])
    open(os.path.join(OUT, "sats.bin"), "wb").write(data)
    print(f"{len(out)} satellites")
    return data


if __name__ == "__main__": build("--old" in sys.argv)
