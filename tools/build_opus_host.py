#!/usr/bin/env python3
"""Build the vendored fixed-point Opus decoder for host oracle tests."""
from pathlib import Path
import os, subprocess, sys
ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "components/opus"
OUT = ROOT / "build/opus-host"
LIB = ROOT / "build/libopus_host.a"
OUT.mkdir(parents=True, exist_ok=True)
cc = os.environ.get("CC", "gcc")
incs = [f"-I{SRC/'include'}", f"-I{SRC}", f"-I{SRC/'silk'}", f"-I{SRC/'silk/fixed'}", f"-I{SRC/'celt'}"]
defs = ["-DOPUS_BUILD", "-DFIXED_POINT=1", "-DDISABLE_FLOAT_API", "-DVAR_ARRAYS"]
objs = []
for i, sub in enumerate(("src", "silk", "silk/fixed", "celt")):
    for p in sorted((SRC / sub).glob("*.c")):
        obj = OUT / f"{i}_{p.stem}.o"
        objs.append(str(obj))
        r = subprocess.run([cc, "-std=c11", "-O2", *defs, *incs, "-c", str(p), "-o", str(obj)], capture_output=True, text=True)
        if r.returncode:
            print(r.stderr[-4000:], file=sys.stderr); raise SystemExit(1)
subprocess.run(["ar", "rcs", str(LIB), *objs], check=True)
print(f"{LIB} ({len(objs)} objects)")
