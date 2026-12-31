#!/usr/bin/env python3
"""The other digital modes' transmit pulses, src/modes/modes_pulse.c, from the standards, with what the chip takes from the high tones put
back: how much that is follows from src/dmr/dmr_shape.h, which was measured (tools/txshape.py).   python tools/txpulse.py [plain]"""
import os, re, sys
import numpy as np
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); SPAN, FS = 6, 38400
OUTER = [("P25, C4FM", 1800, 4800), ("System Fusion", 2700, 4800), ("NXDN48", 1050, 2400), ("NXDN96", 2400, 4800), ("D-STAR", 1200, 4800), ("M17", 2400, 4800)]
KIND = ["c4fm", "rrc2", "rrc2", "rrc2", "gauss", "rrc5"]

def ideal(kind, f, r):
    f = np.abs(f); a = .5 if kind == "rrc5" else .2
    if kind == "gauss": return np.exp(-(f / (.5 * r)) ** 2 * np.log(2) / 2) * np.sinc(f / r)
    rc = np.where(f <= r / 2 * (1 - a), 1, np.where(f < r / 2 * (1 + a), .5 + .5 * np.cos(np.pi * (f - r / 2 * (1 - a)) / (r * a)), 0))
    return rc / np.sinc(f / r) if kind == "c4fm" else np.sqrt(rc)

def chip():
    """The chip's own response from the table that undoes it: magnitude and phase, smooth; flat above what was measured."""
    h = np.array([float(v) for v in re.findall(r"(-?\d+\.\d+)f", open(os.path.join(ROOT, "src", "dmr", "dmr_shape.h")).read())])
    f = np.arange(50, 2650, 50.); t = (np.arange(len(h)) - SPAN * 8) / FS; G = np.exp(-2j * np.pi * np.outer(f, t)) @ h / 8
    q = ideal("rrc2", f, 4800); H = q / G; u = f / 1000; w = q + .02
    mag = np.polyfit(u ** 2, np.log(np.abs(H)), 3, w=w); P = np.stack([u, u ** 3, u ** 5], 1); ph = np.linalg.lstsq(P * w[:, None], np.unwrap(np.angle(H)) * w, rcond=None)[0]
    def r(f):
        v = np.minimum(np.abs(f), 2700) / 1000; return np.exp(np.polyval(mag, v * v) + 1j * np.sign(f) * (ph[0] * v + ph[1] * v ** 3 + ph[2] * v ** 5))
    for q in (300, 1200, 2400, 2700): print(f"chip at {q} Hz: {20 * np.log10(abs(r(np.array([q]))[0])):.1f} dB, {np.angle(r(np.array([q]))[0]) * 57.3:.0f} deg")
    return r

def pulse(kind, r, H):
    s = FS // r; f = np.arange(-6000, 6000.1, 10.); t = (np.arange(2 * SPAN * s + 1) - SPAN * s) / FS
    h = (np.exp(2j * np.pi * np.outer(t, f)) @ (ideal(kind, f, r) / H(f))).real * 10 / r
    return h * np.clip((SPAN * s + 1 - np.abs(np.arange(-SPAN * s, SPAN * s + 1))) / (.75 * s), 0, 1)     # its ends brought to 0

def main():
    H = (lambda f: np.ones(len(f))) if sys.argv[1:] == ["plain"] else chip(); rows = lambda h, k: "".join(k + " ".join(f"{x:.5f}f," for x in h[i:i + 12]) + "\n" for i in range(0, len(h), 12)); o = ""
    p = [pulse(k, r, H) for k, (_, _, r) in zip(KIND, OUTER)]
    for (n, hz, r), h in zip(OUTER, p): s = FS // r; print(f"{n:14} the farthest {round(hz * max(np.abs(h[i::s]).sum() for i in range(s)))} Hz")
    for i, ((n, hz, r), h) in enumerate(zip(OUTER, p)): o += f"    {{ /* {n} */\n" + (rows(h, "        ") if r == 4800 else "        0\n") + "    },\n"
    open(os.path.join(ROOT, "src", "modes", "modes_pulse.c"), "w", newline="\n").write('/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */\n/* tools/txpulse.py makes this: a symbol\'s way of the frequency, 38,400 values a second, by MR_* (modes_rx.h). */\n#include "modes_tx.h"\n'
        + "const float mode_hz[] = {" + ", ".join(f"{hz / (1 if n == 'D-STAR' else 3):.1f}f" for n, hz, _ in OUTER) + "};\nconst float mode_pulse[][2 * PULSE_SPAN * 8 + 1] = {\n" + o + "};\nconst float nxdn48_pulse[2 * PULSE_SPAN * 16 + 1] = {\n" + rows(p[2], "    ") + "};\n")
if __name__ == "__main__": main()
