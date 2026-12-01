#!/usr/bin/env python3
"""Compile real 32-bit LVGL/TJpgDec/app tests, with the production 16 KiB pool."""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
import subprocess
import sys
import struct
import gal_font
import shutil

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/aoitori-host"
LV = ROOT / "managed_components/lvgl__lvgl"
OUT.mkdir(parents=True, exist_ok=True)
CONF = OUT / "conf"
CONF.mkdir(exist_ok=True)
pointer_bytes=4 if os.name=="nt" else struct.calcsize("P")
# Native 64-bit checks use a proportional arena for logical UI testing only.
# This PC runs actual PE32 with the production 16 KiB arena.
configuration='''#ifndef LV_CONF_H
#define LV_CONF_H
#define LV_COLOR_DEPTH 16
#define LV_USE_OS LV_OS_NONE
#define LV_MEM_SIZE (16*1024)
#define LV_USE_LOG 0
#define LV_USE_THEME_DEFAULT 0
#define LV_USE_FONT_COMPRESSED 1
#define LV_USE_TJPGD 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_DEFAULT &lv_font_montserrat_14
#define LV_ASSERT_HANDLER_INCLUDE "aoi_assert.h"
#define LV_ASSERT_HANDLER fprintf(stderr, "LVGL assert %s:%d\\n", __FILE__, __LINE__); abort();
#endif
'''
if pointer_bytes==8: configuration=configuration.replace("(16*1024)","(32*1024)")
(CONF / "lv_conf.h").write_text(configuration)
(CONF / "aoi_assert.h").write_text("#include <stdio.h>\n#include <stdlib.h>\n")
CC = ([sys.executable,"-m","ziglang","cc","-target","i386-windows-gnu"] if os.name=="nt"
      else [os.environ.get("CC","cc")])
AR = [sys.executable,"-m","ziglang","ar"] if os.name=="nt" else [shutil.which("ar") or "ar"]
FLAGS = ["-std=gnu17", "-O1", "-w", "-DLV_CONF_INCLUDE_SIMPLE", "-DAOI_HOST_NO_THREADS",
         "-DAOI_TEST_POINTER_BYTES="+str(pointer_bytes),
         "-I" + str(CONF), "-I" + str(LV)]

def compile_one(src, extra=(), cached=False):
    src = Path(src)
    key = hashlib.sha256(str(src).encode() + src.read_bytes() + repr(FLAGS+list(extra)).encode()
                         + (CONF / "lv_conf.h").read_bytes()).hexdigest()[:20]
    obj = OUT / (src.stem + "-" + key + ".o")
    if not cached or not obj.exists():
        run = subprocess.run(CC + FLAGS + list(extra) + ["-c", str(src), "-o", str(obj)],
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if run.returncode:
            (OUT / (src.stem + "-error.log")).write_bytes(run.stdout)
            raise RuntimeError(src.name + ": " + run.stdout.decode(errors="replace")[:1200])
    return obj

sources = sorted((LV / "src").rglob("*.c"))
print("Building LVGL: pointer bytes",pointer_bytes,"pool",16 if pointer_bytes==4 else 32,"KiB;",len(sources),"units",flush=True)
with ThreadPoolExecutor(max_workers=6) as pool:
    objects = list(pool.map(lambda s: compile_one(s, cached=True), sources))
rsp = OUT / "objects.rsp"
rsp.write_text("\n".join('"' + str(p).replace('\\','/') + '"' for p in objects))
library = OUT / "liblvgl32.a"
# Hashed member names change with configuration. Start a new archive so ar
# cannot retain an older definition ahead of its replacement.
library.unlink(missing_ok=True)
subprocess.run(AR + ["rcs", str(library), "@" + str(rsp)], check=True)
extra = ["-g", "-gdwarf-4"] + ["-I" + str(ROOT / p) for p in
         ("tests/aoitori_host_stubs", "main/aoitori", "components/bsp/include")]
app_sources = ["tests/test_aoitori_runtime.c", "tests/aoitori_gfx_probe.c",
               "tests/aoitori_host_stubs/nvs.c", "main/aoitori/aoitori_ui.c",
               "main/aoitori/aoitori_pack.c", "main/aoitori/aoitori_store.c",
               "main/aoitori/aoitori_text.c", "main/aoitori/aoitori_input.c", "main/aoitori/miniz_tinfl.c",
               "assets/fonts/gal_cjk_16.c", "assets/fonts/gal_cjk_20.c"]
app = [compile_one(ROOT / s, extra) for s in app_sources]
exe = OUT / "test_aoitori_runtime.exe"
subprocess.run(CC + ["-g", "-gdwarf-4"] + [str(o) for o in app] + [str(OUT / "liblvgl32.a"), "-o", str(exe)], check=True)
with (OUT / "font-oracle.bin").open("wb") as f:
    for size in (16,20):
        parsed=gal_font.parse_font(str(ROOT / f"assets/fonts/gal_cjk_{size}.c"))
        chars=set()
        for c in parsed["cmaps"]:
            if c["unicode_list"]:
                chars.update(c["range_start"]+x for x in c["unicode_list"])
            else:
                chars.update(range(c["range_start"],c["range_start"]+c["range_length"]))
        for cp in sorted(chars):
            advance,w,h,x,y,pixels=gal_font.decode_glyph(parsed,cp)
            f.write(struct.pack("<IHHHH",cp,size,w,h,(advance+8)//16))
            f.write(bytes(p*17 for p in pixels))
run = subprocess.run([str(exe), str(ROOT / "build-pack/aoitori.pack")], cwd=OUT,
                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180)
(OUT / "runtime.log").write_bytes(run.stdout)
print(run.stdout.decode("utf-8", errors="replace"))
print("Runtime exit", hex(run.returncode & 0xffffffff))
raise SystemExit(run.returncode)
