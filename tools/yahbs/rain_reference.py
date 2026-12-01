#!/usr/bin/env python3
"""Independent fixed-seed trace for the source-derived rain emitter.

The JavaScript source uses Math.random; this reference fixes the otherwise
unobservable RNG to the device's documented xorshift seed.  It implements the
source spawn order and the 1/8 stage mapping separately from the C renderer.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

SEED = 0x59484253
FP = 65536
# PIXI Container.angle is degrees: source angle=1 is one degree.
COS = 65526
SIN = 1144
CW = 21174203
CH = 12160687
FG, BG = 50, 150
WEIGHTS = (10, 5, 2, 2, 1)


class Ref:
    def __init__(self):
        self.rng = SEED

    def rnd32(self):
        x = self.rng
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        self.rng = x & 0xFFFFFFFF
        return self.rng

    def rnd16(self):
        return self.rnd32() >> 16

    def rand_int(self, n):
        return (self.rnd16() * n) >> 16

    def frame(self):
        r = self.rand_int(20)
        if r < 10:
            return 0
        if r < 15:
            return 1
        if r < 17:
            return 2
        if r < 19:
            return 3
        return 4

    def spawn(self, layer, initial):
        frame = self.frame()
        base = 26214 if layer == "fg" else 19661
        scale = base * (32768 + self.rand_int(32768)) // FP
        if initial:
            x = (self.rnd16() * CW) >> 16
            y = (self.rnd16() * CH) >> 16
        else:
            x = (self.rnd16() * CW) >> 16
            y = -((self.rnd16() * 50 * FP) >> 19) - (80 * scale)
        alpha = 128 + self.rand_int(128)
        speed = (30 * FP // 8) if layer == "fg" else (20 * FP // 8)
        unit = 52429 + self.rand_int(26215)
        vy = speed * unit >> 16
        return {"layer": layer, "frame": frame, "x": x, "y": y,
                "vy": vy, "scale": scale, "alpha": alpha}


def trace(times):
    r = Ref()
    ps = [r.spawn("fg", True) for _ in range(FG)]
    ps += [r.spawn("bg", True) for _ in range(BG)]
    out = []
    steps = 0
    for t in times:
        target = t // 16
        while steps < target:
            for p in ps:
                p["y"] += p["vy"] * 16 // 1000
                h = 80 * p["scale"]
                if p["y"] - h // 2 > CH:
                    p.update(r.spawn(p["layer"], False))
            steps += 1
        for i, p in enumerate(ps):
            out.append((t, i, dict(p)))
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--png", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--times", default="0,1000,3000,6000")
    args = ap.parse_args()
    raw = args.png.read_bytes()
    expected = "e0935c5335c65986437f2c2e0e7c7cdc3c6bd1e603edf6acf6bf8d232331bb4a"
    if hashlib.sha256(raw).hexdigest() != expected:
        raise SystemExit("rain PNG hash does not match the frozen source")
    times = [int(x) for x in args.times.split(",")]
    rows = trace(times)
    with args.out.open("w", encoding="utf-8", newline="\n") as fh:
        fh.write("# time_ms layer index frame x_q16 y_q16 vy_q16 scale_q16 alpha\n")
        for t, i, p in rows:
            fh.write(f"{t} {p['layer']} {i if p['layer']=='fg' else i-FG} "
                     f"{p['frame']} {p['x']} {p['y']} {p['vy']} "
                     f"{p['scale']} {p['alpha']}\n")
    print(f"wrote {args.out}: {len(rows)} rows, times={times}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

