#!/usr/bin/env python3
"""Production audio worker and vendored fixed-point Opus, controlled RTOS/BSP."""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import hashlib
import shutil
import subprocess
import sys

R=Path(__file__).resolve().parents[1]
O=R/"build/aoitori-audio-host"
O.mkdir(parents=True,exist_ok=True)
S=R/"components/opus/src_tree"
CC=shutil.which("gcc")
AR=shutil.which("ar")
if not CC or not AR: raise SystemExit("gcc/ar required for pthread RTOS boundary test")
flags=["-std=gnu17","-O1","-w","-DFIXED_POINT=1","-DDISABLE_FLOAT_API=1","-DVAR_ARRAYS=1",
       "-DOPUS_HAVE_RTCD=0","-DOPUS_BUILD=1",'-DPACKAGE_VERSION="1.5.2"']
flags += ["-I"+str(S/p) for p in (".","include","celt","silk","src")]
def compile_one(src):
    key=hashlib.sha256(src.read_bytes()+repr(flags).encode()).hexdigest()[:20]
    obj=O/(src.stem+"-"+key+".o")
    if not obj.exists(): subprocess.run([CC]+flags+["-c",str(src),"-o",str(obj)],check=True)
    return obj
sources=[p for d in ("celt","silk","silk/fixed","src") for p in (S/d).glob("*.c")]
with ThreadPoolExecutor(max_workers=6) as pool: objects=list(pool.map(compile_one,sources))
rsp=O/"opus.rsp"
rsp.write_text("\n".join('"'+str(p).replace('\\','/')+'"' for p in objects))
lib=O/"libopus-host.a"
lib.unlink(missing_ok=True)
subprocess.run([AR,"rcs",str(lib),"@"+str(rsp)],check=True)
includes=["-I"+str(R/p) for p in ("tests/aoitori_host_stubs","main/aoitori")]+["-I"+str(S/"include")]
exe=O/"test_aoitori_audio.exe"
src=[R/p for p in ("tests/test_aoitori_audio.c","main/aoitori/aoitori_audio.c",
                   "main/aoitori/aoitori_pack.c","main/aoitori/miniz_tinfl.c")]
subprocess.run([CC,"-std=gnu17","-O1","-Wall","-Wextra","-DAOI_PACK_HOST_THREADS"]+includes+
               [str(p) for p in src]+[str(lib),"-pthread","-Wl,--wrap=opus_decoder_init",
               "-Wl,--wrap=opus_decoder_create","-o",str(exe)],check=True)
run=subprocess.run([str(exe),str(R/"build-pack/aoitori.pack")],stdout=subprocess.PIPE,
                   stderr=subprocess.STDOUT,timeout=180)
(O/"audio.log").write_bytes(run.stdout)
print(run.stdout.decode(errors="replace"))
raise SystemExit(run.returncode)
