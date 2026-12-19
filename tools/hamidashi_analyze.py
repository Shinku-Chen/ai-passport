#!/usr/bin/env python3
"""Hamidashi Creative graph reachability and data structure audit."""
from __future__ import annotations

import argparse
import heapq
import json
import re
import sys
from collections import Counter, defaultdict, deque
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SOURCE = ROOT / "build" / "upstream-hamidashi"


def load_graph(common: Path) -> dict:
    text = (common / "graph.js").read_text(encoding="utf-8")
    m = re.search(r"export const graph\s*=\s*(\{.*\})", text, re.S)
    return json.loads(m.group(1))


def flag_value(name, flags, progress):
    if name == "g_hiy":
        return 1 if progress.get("hiyClear") else 0
    if name == "g_kan":
        return 1 if progress.get("kanClear") else 0
    if name == "g_asu":
        return 1 if progress.get("asuClear") else 0
    if name == "g_shi":
        return 1 if progress.get("shiClear") else 0
    return flags.get(name, 0)


def matches(when, flags, progress):
    if not when:
        return True
    expr = str(when[0])
    negate = bool(when[1]) if len(when) > 1 else False
    ok = True
    for part in expr.split("&&"):
        m = re.fullmatch(r"(\w+)\s*(==|!=|>=|<=|>|<)\s*(-?\d+)", part.strip())
        if not m:
            raise ValueError("unknown condition: " + part)
        lhs = flag_value(m.group(1), flags, progress)
        rhs = int(m.group(3))
        op = m.group(2)
        ok = ok and {
            "==": lhs == rhs, "!=": lhs != rhs, ">=": lhs >= rhs,
            "<=": lhs <= rhs, ">": lhs > rhs, "<": lhs < rhs,
        }[op]
    return (not ok) if negate else ok


def apply_pair(flags, pair):
    key, val = pair
    if isinstance(val, str) and val.startswith("+"):
        flags[key] = flags.get(key, 0) + int(val[1:] or 0)
    elif isinstance(val, str) and val.startswith("@"):
        flags[key] = flags.get(val[1:], 0)
    else:
        flags[key] = int(val)


def explore(graph, start, init_flags=None, progression_chapter=False):
    nodes = graph["nodes"]
    init_flags = dict(init_flags or {})
    start_state = (start, tuple(sorted(init_flags.items())), ())
    dist = {start_state: 0}
    heap = [(0, start_state)]
    parent = {start_state: None}
    reachable_nodes = set()
    choices = {}
    endings = {}
    dead = []
    frames_seen = set()
    max_steps_guard = 0

    def freeze_flags(flags):
        return tuple(sorted(flags.items()))

    while heap:
        cost, state = heapq.heappop(heap)
        if cost != dist.get(state):
            continue
        node_id, ft, pt = state
        if node_id == "@end":
            continue
        if node_id not in nodes:
            dead.append(("missing", node_id))
            continue
        reachable_nodes.add(node_id)
        n = nodes[node_id]
        flags = dict(ft)
        progress = dict(pt)
        for pair in n.get("sets", []) or []:
            apply_pair(flags, pair)

        if n["count"] > 0:
            frames_seen.add(node_id)
        # complete flags when node completes (not chapter jump)
        if not progression_chapter:
            for comp in n.get("complete", []) or []:
                progress[comp] = True

        if n.get("choices"):
            for ci, ch in enumerate(n["choices"]):
                if not matches(ch.get("when"), flags, progress):
                    continue
                cid = (node_id, ci)
                if cid not in choices or cost < choices[cid]["cost"]:
                    choices[cid] = {
                        "node": node_id, "index": ci, "text": ch.get("text", ""),
                        "to": ch.get("to"), "cost": cost,
                    }
                f2 = dict(flags)
                for pair in ([ch["effect"]] if ch.get("effect") else []):
                    apply_pair(f2, pair)
                to = ch.get("to")
                if to == "@end":
                    if "ending" in n and n["ending"] not in endings:
                        endings[n["ending"]] = {
                            "node": node_id, "route": n.get("route"),
                            "title": n.get("title"), "choices": choices_at(parent, state) + [(node_id, ci, ch.get("text", ""))],
                            "choice_count": cost + 1,
                        }
                    continue
                next_state = (to, freeze_flags(f2), tuple(sorted(progress.items())))
                nc = cost + 1
                if nc < dist.get(next_state, 10**9):
                    dist[next_state] = nc
                    parent[next_state] = (state, (node_id, ci, ch.get("text", "")))
                    heapq.heappush(heap, (nc, next_state))
        else:
            nxt = None
            for x in n.get("next", []) or []:
                if matches(x.get("when"), flags, progress):
                    nxt = x["to"]
                    break
            if nxt is None:
                dead.append(("no_next", node_id))
                continue
            if nxt == "@end":
                if "ending" in n and n["ending"] not in endings:
                    endings[n["ending"]] = {
                        "node": node_id, "route": n.get("route"),
                        "title": n.get("title"), "choices": choices_at(parent, state),
                        "choice_count": cost,
                    }
                continue
            next_state = (nxt, freeze_flags(flags), tuple(sorted(progress.items())))
            if cost < dist.get(next_state, 10**9):
                dist[next_state] = cost
                parent[next_state] = (state, None)
                heapq.heappush(heap, (cost, next_state))
    return {
        "states": len(dist),
        "reachable_nodes": reachable_nodes,
        "choices": choices,
        "endings": endings,
        "dead": dead,
    }


def choices_at(parent, state):
    out = []
    cur = state
    while cur in parent and parent[cur] is not None:
        prev, step = parent[cur]
        if step is not None:
            out.append(step)
        cur = prev
    out.reverse()
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--source", type=Path, default=DEFAULT_SOURCE)
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()
    common = args.source / "src" / "common"
    graph = load_graph(common)
    nodes = graph["nodes"]

    # Story integrity checks
    total_frames = 0
    total_chars = 0
    chunk_count = 0
    frames_by_prefix = Counter()
    chars_by_prefix = Counter()
    node_refs = {}
    for nid, n in nodes.items():
        frames = []
        for ch in n["chunks"]:
            chunk_count += 1
            p = common / "story" / ch["file"]
            arr = json.loads(p.read_text(encoding="utf-8"))
            if len(arr) != int(ch["count"]):
                raise SystemExit("chunk count mismatch: " + nid)
            frames.extend(arr)
        if len(frames) != int(n["count"]):
            raise SystemExit("node frame mismatch: " + nid)
        total_frames += len(frames)
        chars = sum(len(fr.get("t", "")) for fr in frames)
        total_chars += chars
        prefix = nid.split("_")[0]
        frames_by_prefix[prefix] += len(frames)
        chars_by_prefix[prefix] += chars
        refs = set()
        for fr in frames:
            if fr.get("b"):
                refs.add(fr["b"])
            for it in fr.get("p", []) or []:
                refs.add(it[0])
                refs.add(it[7])
        node_refs[nid] = sorted(refs)

    normal = explore(graph, graph["initial"])
    memory_results = []
    mem_nodes = set()
    mem_choices = {}
    for m in graph.get("memories", []):
        r = explore(graph, m["node"], {"is_scene": 1}, progression_chapter=True)
        memory_results.append({
            "id": m.get("id"), "char": m.get("char"), "title": m.get("title"),
            "node": m.get("node"), "reachable_nodes": sorted(r["reachable_nodes"]),
            "reachable_count": len(r["reachable_nodes"]), "dead": r["dead"],
            "ends_at_end": True,
        })
        mem_nodes |= r["reachable_nodes"]
        mem_choices.update(r["choices"])

    directory_entries = []
    dir_nodes = set()
    dir_choices = {}
    for grp in graph.get("directory", []):
        for it in grp.get("items", []):
            directory_entries.append({"group": grp.get("id"), "title": it.get("title"), "node": it.get("node")})
            r = explore(graph, it["node"], {}, progression_chapter=True)
            dir_nodes |= r["reachable_nodes"]
            dir_choices.update(r["choices"])

    all_reached = set(normal["reachable_nodes"]) | mem_nodes | dir_nodes
    all_choices = {}
    all_choices.update(normal["choices"])
    all_choices.update(mem_choices)
    all_choices.update(dir_choices)
    # chapter-select starts from each group's first node too; all directory entries covered above
    all_choices_expected = [(nid, i, ch) for nid, n in nodes.items() for i, ch in enumerate(n.get("choices", []) or [])]
    unreachable_nodes = sorted(set(nodes) - all_reached)
    unreachable_choices = [
        {"node": nid, "index": i, "text": ch.get("text", "")}
        for nid, i, ch in all_choices_expected if (nid, i) not in all_choices
    ]
    endings = []
    for name, info in sorted(normal["endings"].items()):
        endings.append({
            "ending": name, "node": info["node"], "route": info["route"],
            "title": info["title"], "choice_count": info["choice_count"],
            "choices": [
                {"node": n, "index": i + 1, "text": txt} for n, i, txt in info["choices"]
            ],
        })

    report = {
        "source": "https://github.com/xuanyide01/hamidashi-rw5",
        "graph_initial": graph["initial"],
        "counts": {
            "nodes": len(nodes), "chunks": chunk_count, "frames": total_frames,
            "text_chars": total_chars, "choices_nodes": sum(1 for n in nodes.values() if n.get("choices")),
            "choice_options": sum(len(n.get("choices", []) or []) for n in nodes.values()),
            "choices_total": sum(len(n.get("choices", []) or []) for n in nodes.values()),
            "endings": sum(1 for n in nodes.values() if "ending" in n),
            "memories": len(graph.get("memories", [])),
            "directory_groups": len(graph.get("directory", [])),
            "directory_items": len(directory_entries),
            "frames_by_prefix": dict(frames_by_prefix),
            "chars_by_prefix": dict(chars_by_prefix),
        },
        "normal_new_game": {
            "reachable_nodes": len(normal["reachable_nodes"]),
            "reachable_choices": len(normal["choices"]),
            "endings": endings,
            "dead": normal["dead"],
        },
        "memory_mode": memory_results,
        "directory_entries": directory_entries,
        "combined": {
            "normal_nodes": sorted(normal["reachable_nodes"]),
            "memory_nodes": sorted(mem_nodes),
            "directory_nodes": sorted(dir_nodes),
            "all_reached_nodes": len(all_reached),
            "unreachable_nodes": unreachable_nodes,
            "reachable_choice_options": len(all_choices),
            "unreachable_choice_options": unreachable_choices,
            "normal_endings_found": len(normal["endings"]),
        },
        "node_refs": node_refs,
    }
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps({
        "nodes": len(nodes), "frames": total_frames, "chars": total_chars,
        "choice_nodes": report["counts"]["choices_nodes"],
        "choice_options": report["counts"]["choice_options"],
        "endings_normal": len(normal["endings"]),
        "memories": len(memory_results),
        "directory_items": len(directory_entries),
        "all_reached_nodes": len(all_reached),
        "unreachable_nodes": unreachable_nodes,
        "unreachable_choices": unreachable_choices,
    }, ensure_ascii=False))


if __name__ == "__main__":
    main()
