#!/usr/bin/env python3
"""Independent intro timing reference from WebGAL CSS/JS evidence.

CSS: .fadeIn opacity 0 -> 1, 1.5 s ease-out (cubic-bezier(0,0,.58,1)).
JS: line i animationDelay = delayTime * i (default 1500 ms); blocking ends at
1000 + delayTime * lineCount; hold persists; userForward shows all on first
interaction and unmounts on the second.
"""
from __future__ import annotations

import argparse


def bezier_y(x: float) -> float:
    def bx(t):
        return 3 * (1 - t) ** 2 * t * 0.0 + 3 * (1 - t) * t * t * 0.58 + t ** 3
    def by(t):
        return 3 * (1 - t) ** 2 * t * 0.0 + 3 * (1 - t) * t * t * 1.0 + t ** 3
    lo, hi = 0.0, 1.0
    for _ in range(60):
        mid = (lo + hi) / 2
        if bx(mid) < x:
            lo = mid
        else:
            hi = mid
    return by((lo + hi) / 2)


def alpha(elapsed: int) -> int:
    if elapsed <= 0:
        return 0
    if elapsed >= 1500:
        return 255
    # mirror the 1/32 table + linear interpolation used by the C helper
    table = [round(bezier_y(i / 32) * 255) for i in range(33)]
    pos = elapsed * 32
    idx, frac = divmod(pos, 1500)
    if idx >= 32:
        return 255
    return (table[idx] * (1500 - frac) + table[idx + 1] * frac) // 1500


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    times = [0, 750, 1500, 2250, 3000, 4500]
    lines = 3
    with open(args.out, "w", encoding="utf-8", newline="\n") as fh:
        fh.write("# time_ms shown blocking alpha0 alpha1 alpha2\n")
        for t in times:
            shown = sum(1 for i in range(lines) if t >= 1500 * i)
            blocking = 1 if t < 1000 + 1500 * lines else 0
            aa = [alpha(t - 1500 * i) for i in range(lines)]
            fh.write(f"{t} {shown} {blocking} {aa[0]} {aa[1]} {aa[2]}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

