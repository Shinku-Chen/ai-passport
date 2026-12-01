#!/usr/bin/env python3
"""Freeze a complete, rebuildable capsule for the Mahoyo port candidate.

Writes <out>/ with:
  source/            every file that differs from the base commit or is new
                     (plus the vendored Opus tree, fonts and tools), at its
                     repository-relative path
  artifacts/         full image + manifest, app.bin, pack + json, ELF, MAP
  config/            the real sdkconfig, sdkconfig.defaults, partitions.csv,
                     dependencies.lock, component CMake, idf_component.yml
  manifest.json      per-file sha256, sizes, base commit, toolchain, build ids
  MANIFEST.sha256    sha256 of every file in the capsule
"""

import hashlib
import json
import os
import shutil
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE = "b9909c13605413142fb35f28aabcc494a666fa00"
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(REPO, "..", "v3-freeze")
BUILD = os.path.join(REPO, "build")


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def git(*args):
    return subprocess.run(["git", *args], cwd=REPO, capture_output=True, text=True,
                          check=False).stdout


def collect_sources():
    out = []
    for line in git("diff", "--name-status", BASE, "HEAD").splitlines():
        pass
    status = git("status", "--porcelain").splitlines()
    changed = set()
    for line in status:
        rel = line[3:].strip()
        if not rel:
            continue
        if rel.startswith("build") or rel.startswith("build-pack") or rel.startswith("managed_components"):
            continue
        if rel.startswith('"') and rel.endswith('"'):
            rel = rel[1:-1]
        changed.add(rel.replace("\\", "/"))
    # 记录基线提交以来的全部跟踪改动（含已删除）
    for line in git("diff", "--name-only", BASE).splitlines():
        if line:
            changed.add(line.replace("\\", "/"))
    changed.add("components/opus")       # vendored decoder tree
    changed.add("assets/fonts")
    changed.add("tools")
    changed.add("tests")
    for rel in sorted(changed):
        src = os.path.join(REPO, rel)
        if os.path.isdir(src):
            for root, _, files in os.walk(src):
                if "__pycache__" in root:
                    continue
                for f in files:
                    p = os.path.join(root, f)
                    out.append(os.path.relpath(p, REPO))
        elif os.path.isfile(src):
            out.append(rel)
    return out


def main():
    os.makedirs(OUT, exist_ok=True)
    src_dir = os.path.join(OUT, "source")
    art_dir = os.path.join(OUT, "artifacts")
    cfg_dir = os.path.join(OUT, "config")
    for d in (src_dir, art_dir, cfg_dir):
        os.makedirs(d, exist_ok=True)

    seen = {}
    for rel in collect_sources():
        key = rel.replace("\\", "/").lower()
        if key not in seen or len(rel) < len(seen[key]):
            seen[key] = rel
    files = sorted(seen.values())
    entries = []
    for rel in files:
        src = os.path.join(REPO, rel)
        dst = os.path.join(src_dir, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(src, dst)
        entries.append({"path": rel, "bytes": os.path.getsize(src), "sha256": sha256(src)})

    artifact_map = {
        "FoloToy-AI-Passport-full.bin": os.path.join(BUILD, "FoloToy-AI-Passport-full.bin"),
        "FoloToy-AI-Passport.bin": os.path.join(BUILD, "FoloToy-AI-Passport.bin"),
        "FoloToy-AI-Passport.elf": os.path.join(BUILD, "FoloToy-AI-Passport.elf"),
        "FoloToy-AI-Passport.map": os.path.join(BUILD, "FoloToy-AI-Passport.map"),
        "mahoyo.pack": os.path.join(REPO, "build-pack", "mahoyo.pack"),
        "mahoyo.pack.json": os.path.join(REPO, "build-pack", "mahoyo.pack.json"),
        "FoloToy-AI-Passport-full.bin.json": os.path.join(BUILD, "FoloToy-AI-Passport-full.bin.json"),
    }
    arts = []
    for name, path in artifact_map.items():
        if not os.path.isfile(path):
            continue
        shutil.copy2(path, os.path.join(art_dir, name))
        arts.append({"name": name, "bytes": os.path.getsize(path), "sha256": sha256(path)})

    cfg_map = {
        "sdkconfig": os.path.join(BUILD, "config", "sdkconfig"),
        "sdkconfig.defaults": os.path.join(REPO, "sdkconfig.defaults"),
        "partitions.csv": os.path.join(REPO, "partitions.csv"),
        "dependencies.lock": os.path.join(REPO, "dependencies.lock"),
        "main-CMakeLists.txt": os.path.join(REPO, "main", "CMakeLists.txt"),
        "main-idf_component.yml": os.path.join(REPO, "main", "idf_component.yml"),
        "opus-CMakeLists.txt": os.path.join(REPO, "components", "opus", "CMakeLists.txt"),
        "opus-config.h": os.path.join(REPO, "components", "opus", "config.h"),
    }
    cfgs = []
    for name, path in cfg_map.items():
        if not os.path.isfile(path):
            continue
        shutil.copy2(path, os.path.join(cfg_dir, name))
        cfgs.append({"name": name, "bytes": os.path.getsize(path), "sha256": sha256(path)})

    manifest = {
        "candidate": "v3",
        "base_commit": BASE,
        "branch": git("rev-parse", "--abbrev-ref", "HEAD").strip(),
        "head": git("rev-parse", "HEAD").strip(),
        "sources": entries,
        "artifacts": arts,
        "config": cfgs,
        "tools": {
            "idf": "ESP-IDF v5.5.3",
            "python": sys.version.split()[0],
            "opus_pin": "xiph/opus v1.5.2 ddbe48383984d56acd9e1ab6a090c54ca6b735a6",
            "source_pin": "xuanyide01/mahoyo-rw5 921ce071c533934854aa017b886bb1e77f7f59a8",
        },
    }
    with open(os.path.join(OUT, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=1)

    lines = []
    for root, _, fs in os.walk(OUT):
        for f in fs:
            p = os.path.join(root, f)
            rel = os.path.relpath(p, OUT).replace("\\", "/")
            if rel == "MANIFEST.sha256":
                continue
            lines.append(f"{sha256(p)}  {rel}")
    with open(os.path.join(OUT, "MANIFEST.sha256"), "w", encoding="utf-8") as f:
        f.write("\n".join(sorted(lines)) + "\n")
    print(f"frozen {len(entries)} sources, {len(arts)} artifacts, {len(cfgs)} config files -> {OUT}")
    print(f"manifest files: {len(lines)}")


if __name__ == "__main__":
    main()
