#!/usr/bin/env python3
"""Parse the frozen WebGAL scripts into the port's bounded instruction IR.

The parser keeps the original UTF-8 text byte-for-byte (only the statement
terminator and engine arguments are removed), resolves labels/choices/scene
targets, and records the source line of every instruction.  It rejects any
command or argument shape the native VM does not implement instead of skipping
it silently.
"""
from __future__ import annotations

import json
import re
from dataclasses import dataclass, field
from pathlib import Path

COMMANDS = {
    "bgm", "changeBg", "changeFigure", "changeScene", "choose", "intro",
    "jumpLabel", "label", "pixiInit", "pixiPerform", "playEffect", "setVar",
    "unlockCg", "end",
}
SCENES = ("start", "ch1_days", "ch2_letter", "ch3_choice", "good_end", "bad_end")
# The two translated entry points are deliberately not frozen or parsed.
UNSUPPORTED_SCENE_PREFIXES = ("en/", "zh_TW/")

DEFAULT_BG_FADE_MS = 1000
DEFAULT_FIG_FADE_MS = 200


@dataclass
class Sentence:
    scene: str
    line: int
    op: str
    content: str
    args: dict[str, str] = field(default_factory=dict)
    raw: str = ""
    text_off: int = 0  # assigned by the pack builder


def _split_args(body: str) -> tuple[str, dict[str, str]]:
    """Split `content -arg=value -flag` without touching ordinary prose.

    Argument values may contain spaces (`-name=Gemini 的新皮肤`), so the tail is
    split on the next ` -name` boundary rather than on whitespace.  A '-' in
    dialogue is only accepted when every tail token is a WebGAL argument.
    """
    args: dict[str, str] = {}
    text = body.rstrip()
    for m in re.finditer(r"\s+-(?=[A-Za-z])", text):
        tail = text[m.start():].strip()
        tokens = re.split(r"\s+-(?=[A-Za-z])", tail)
        # re.split leaves a leading '-' on the first token only when tail
        # starts with '-'; strip it.
        tokens[0] = tokens[0].lstrip("-")
        parsed: dict[str, str] = {}
        ok = True
        for token in tokens:
            mm = re.match(r"^([A-Za-z][A-Za-z0-9_]*)(?:=(.*))?$", token)
            if not mm:
                ok = False
                break
            name, value = mm.group(1), mm.group(2)
            if name in parsed:
                ok = False
                break
            parsed[name] = value if value is not None else "1"
        if not ok:
            continue
        args = parsed
        text = text[:m.start()].rstrip()
        break
    return text, args


def parse_script(scene: str, text: str) -> list[Sentence]:
    out: list[Sentence] = []
    for lineno, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith(";"):
            continue
        if not line.endswith(";"):
            raise ValueError(f"{scene}:{lineno}: statement does not end with ';': {raw!r}")
        body = line[:-1]
        if body.startswith(":"):
            content = body[1:]
            out.append(Sentence(scene, lineno, "say", content, {}, raw))
            continue
        if body.startswith("pixiInit"):
            rest = body[len("pixiInit"):]
            content, args = _split_args(rest)
            if content.strip():
                raise ValueError(f"{scene}:{lineno}: pixiInit content {content!r}")
            out.append(Sentence(scene, lineno, "pixiInit", "", args, raw))
            continue
        if body.startswith("end"):
            rest = body[len("end"):]
            content, args = _split_args(rest)
            if content.strip() or args:
                raise ValueError(f"{scene}:{lineno}: end with content/args {raw!r}")
            out.append(Sentence(scene, lineno, "end", "", {}, raw))
            continue
        m = re.match(r"^([A-Za-z][A-Za-z0-9]*):(.*)$", body)
        if m and m.group(1) in COMMANDS:
            op = m.group(1)
            content, args = _split_args(m.group(2))
            out.append(Sentence(scene, lineno, op, content, args, raw))
            continue
        m = re.match(r"^([^:]{1,24}):(.*)$", body)
        if m:
            speaker = m.group(1)
            content, args = _split_args(m.group(2))
            if args:
                raise ValueError(f"{scene}:{lineno}: args on dialogue: {raw!r}")
            out.append(Sentence(scene, lineno, "say", content, {"speaker": speaker}, raw))
            continue
        raise ValueError(f"{scene}:{lineno}: unrecognised statement {raw!r}")
    return out


def load_scripts(raw_dir: Path) -> dict[str, list[Sentence]]:
    scenes: dict[str, list[Sentence]] = {}
    for name in SCENES:
        text = (raw_dir / f"{name}.txt").read_text(encoding="utf-8")
        scenes[name] = parse_script(name, text)
    return scenes


_VAR_RE = re.compile(r'^\s*([A-Za-z_][A-Za-z0-9_]*)\s*(==|!=)\s*"([^"]*)"\s*$')


def parse_when(expr: str) -> tuple[str, str, str]:
    m = _VAR_RE.match(expr)
    if not m:
        raise ValueError(f"unsupported -when expression: {expr!r}")
    if m.group(2) != "==":
        raise ValueError(f"only equality -when is implemented: {expr!r}")
    return m.group(1), m.group(2), m.group(3)


def validate(scenes: dict[str, list[Sentence]]) -> dict:
    """Statically validate targets, arguments and collect flow facts."""
    labels: dict[str, dict[str, int]] = {s: {} for s in scenes}
    choices: list[dict] = []
    scene_targets: set[str] = set()
    for scene, sentences in scenes.items():
        for pc, s in enumerate(sentences):
            if s.op == "label":
                if not s.content:
                    raise ValueError(f"{scene}:{s.line}: empty label")
                if s.content in labels[scene]:
                    raise ValueError(f"{scene}:{s.line}: duplicate label {s.content}")
                labels[scene][s.content] = pc
            elif s.op == "choose":
                if "when" in s.args:
                    raise ValueError(f"{scene}:{s.line}: choose with -when unsupported")
                opts = []
                for part in s.content.split("|"):
                    if ":" not in part:
                        raise ValueError(f"{scene}:{s.line}: option without target: {part!r}")
                    text, target = part.rsplit(":", 1)
                    if target.startswith(UNSUPPORTED_SCENE_PREFIXES):
                        opts.append({"text": text, "gate": "unported_translation",
                                     "target": target})
                    elif target.endswith(".txt"):
                        scene_targets.add(target)
                        opts.append({"text": text, "target_scene": target[:-4]})
                    else:
                        opts.append({"text": text, "target_label": target})
                choices.append({"scene": scene, "line": s.line, "options": opts})
    for scene, sentences in scenes.items():
        for s in sentences:
            if s.op == "jumpLabel":
                if s.content not in labels[scene]:
                    raise ValueError(f"{scene}:{s.line}: unknown label {s.content}")
                if "when" in s.args:
                    parse_when(s.args["when"])
            elif s.op == "changeScene":
                target = s.content[:-4] if s.content.endswith(".txt") else s.content
                if target not in scenes:
                    raise ValueError(f"{scene}:{s.line}: unknown scene {s.content}")
            elif s.op == "setVar":
                if "=" not in s.content:
                    raise ValueError(f"{scene}:{s.line}: setVar without =")
            elif s.op == "changeFigure":
                pos = "center"
                for p in ("left", "right"):
                    if p in s.args:
                        pos = p
                if s.content == "":
                    raise ValueError(f"{scene}:{s.line}: empty changeFigure")
            elif s.op == "pixiPerform":
                if s.content != "rain":
                    raise ValueError(f"{scene}:{s.line}: unsupported pixi perform {s.content}")
            elif s.op == "intro":
                if not s.content:
                    raise ValueError(f"{scene}:{s.line}: empty intro")
            elif s.op == "playEffect":
                if s.content == "none":
                    if "id" not in s.args:
                        raise ValueError(f"{scene}:{s.line}: stop effect without id")
                elif "id" in s.args and "volume" not in s.args:
                    raise ValueError(f"{scene}:{s.line}: looping effect without volume")
    for c in choices:
        for o in c["options"]:
            if "target_label" in o and o["target_label"] not in labels[c["scene"]]:
                raise ValueError(f"{c['scene']}:{c['line']}: unknown choice label {o['target_label']}")
            if "target_scene" in o and o["target_scene"] not in scenes:
                raise ValueError(f"{c['scene']}:{c['line']}: unknown choice scene {o['target_scene']}")
    return {
        "labels": labels,
        "choices": choices,
        "scene_targets": sorted(scene_targets),
    }


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[2]
    scenes = load_scripts(root / "source" / "raw" / "scene")
    info = validate(scenes)
    total = sum(len(v) for v in scenes.values())
    print(json.dumps({"scenes": {k: len(v) for k, v in scenes.items()},
                      "instructions": total,
                      "choices": info["choices"],
                      "labels": info["labels"]}, ensure_ascii=False, indent=2))
