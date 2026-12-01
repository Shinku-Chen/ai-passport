#!/usr/bin/env node
// tools/mahoyo_reach.js — 用上游 engine.js 穷举《魔法使之夜》移植的合法可达状态。
//
// 入口与上游 UI 一致（不只是首页）：
//   * 从头开始            graph.initial，progression='story'
//   * 篇章选择：本篇主线  每个 main 章节节点，progression='story'
//   * 篇章选择：番外      每个 extra 章节节点，progression='chapter'（试读）
//   * 篇章选择：Tea Time  每个 teatime 节点，progression='chapter'（试读）
//   * 篇章选择：知更鸟    4 个章节起点 + wikInitial，progression='story'
//
// 状态 = (node, index, f20, f21, f22)；每次 locate 都重新求值，所以条件边、
// 条件选项不会因为缓存下一节点而被跳过。输出是 C 侧 gal_graph 的对照基准。
//
// 用法: node tools/mahoyo_reach.js <source-checkout> <out.json>

const fs = require('node:fs');
const path = require('node:path');
const { pathToFileURL } = require('node:url');

const WIK_STARTS = ['wik_titlein', 'wik_chap2start', 'wik_chap3start', 'wik_chap4start'];

async function main() {
  const src = process.argv[2];
  const out = process.argv[3];
  if (!src || !out) {
    console.error('usage: mahoyo_reach.js <source-checkout> <out.json>');
    process.exit(2);
  }
  const { graph } = await import(pathToFileURL(path.join(src, 'src/common/graph.js')).href);
  const engine = await import(pathToFileURL(path.join(src, 'src/common/engine.js')).href);

  const FLAGS = ['f20', 'f21', 'f22'];
  const fkey = (flag) => FLAGS.map((f) => (flag[f] || 0)).join(',');
  const skey = (node, index, flag) => node + '|' + index + '|' + fkey(flag);

  const seeds = [];
  seeds.push({ node: graph.initial, progression: 'story', origin: 'new-game' });
  for (const c of graph.chapters) {
    const progression = (c.section === 'main' || c.section === 'wik') ? 'story' : 'chapter';
    seeds.push({ node: c.id, progression, origin: 'chapter:' + c.id });
  }
  for (const id of WIK_STARTS) {
    seeds.push({ node: id, progression: 'story', origin: 'wik:' + id });
  }
  seeds.push({ node: graph.wikInitial, progression: 'story', origin: 'wik-initial' });

  const frames = new Set();
  const frameOrigins = new Map();
  const choices = new Set();
  const options = new Map();
  const terminals = new Map();
  const perSeed = new Map();
  const errors = [];
  const stack = [];

  // engine.js 的 advance/choose 会 push history，所以每次都要给完整状态对象。
  const mk = (node, index, flag, progress, progression) => ({
    format: 1, node, index, flag: Object.assign({}, flag),
    progress: Object.assign({}, progress), history: [], progression, preview: '',
  });

  for (const seed of seeds) {
    perSeed.set(seed.origin, { frames: 0, options: 0, terminals: 0, states: 0 });
  }

  // 每个 seed 单独走一遍，便于把可达性归属到入口。
  for (const seed of seeds) {
    const seen = new Set();
    stack.length = 0;
    stack.push({ node: seed.node, index: 0, flag: {}, progress: {},
                 progression: seed.progression, origin: seed.origin });
    const stats = perSeed.get(seed.origin);
    let guard = 0;
    while (stack.length) {
      if (++guard > 3000000) { errors.push('iteration cap at ' + seed.origin); break; }
      const s0 = stack.pop();
      const k = skey(s0.node, s0.index, s0.flag);
      if (seen.has(k)) continue;
      seen.add(k);
      stats.states++;

      const s = mk(s0.node, s0.index, s0.flag, s0.progress, s0.progression);
      const flagCopy = Object.assign({}, s0.flag);
      let loc;
      try {
        loc = engine.locate(graph, s);
      } catch (e) {
        errors.push(seed.origin + ' locate ' + s.node + '|' + s.index + ': ' + e.message);
        continue;
      }
      // locate 可能沿边跳节点；记录跳转后的真实位置。
      if (s.node !== s0.node || s.index !== s0.index) {
        stack.push({ node: s.node, index: s.index, flag: flagCopy, progress: s.progress,
                     progression: seed.progression, origin: seed.origin });
        continue;
      }

      if (loc.type === 'frame') {
        const fk = s.node + '|' + s.index;
        frames.add(fk);
        stats.frames++;
        if (!frameOrigins.has(fk)) frameOrigins.set(fk, seed.origin);
        const t = mk(s.node, s.index, s0.flag, s.progress, s.progression);
        try {
          engine.advance(graph, t);
        } catch (e) {
          errors.push(seed.origin + ' advance ' + fk + ': ' + e.message);
          continue;
        }
        stack.push({ node: t.node, index: t.index, flag: t.flag, progress: t.progress,
                     progression: seed.progression, origin: seed.origin });
        continue;
      }
      if (loc.type === 'choice') {
        const ck = skey(s.node, s.index, flagCopy);
        choices.add(ck);
        for (let i = 0; i < loc.items.length; i++) {
          const item = loc.items[i];
          const ok = ck + '#' + i;
          if (!options.has(ok)) {
            options.set(ok, { node: s.node, visible: i, label: item.text, to: item.to,
                              effect: item.effect || null, flags: flagCopy, origin: seed.origin });
          }
          stats.options++;
          const t = mk(s.node, s.index, flagCopy, s.progress, s.progression);
          try {
            engine.choose(graph, t, i);
          } catch (e) {
            errors.push(seed.origin + ' choose ' + s.node + '#' + i + ': ' + e.message);
            continue;
          }
          stack.push({ node: t.node, index: t.index, flag: t.flag, progress: t.progress,
                       progression: seed.progression, origin: seed.origin });
        }
        continue;
      }
      if (loc.type === 'op') {
        const t = mk(s.node, s.index, s0.flag, s.progress, s.progression);
        engine.advance(graph, t);
        stack.push({ node: t.node, index: t.index, flag: t.flag, progress: t.progress,
                     progression: seed.progression, origin: seed.origin });
        continue;
      }
      const info = graph.nodes[s.node] || {};
      const t = terminals.get(s.node) ||
        { title: info.title || '', section: info.section || '', progression: seed.progression,
          flags: [] };
      const fv = fkey(flagCopy);
      if (!t.flags.includes(fv)) t.flags.push(fv);
      terminals.set(s.node, t);
      stats.terminals++;
    }
  }

  const report = {
    source: src,
    initial: graph.initial,
    seeds: seeds.map((s) => s.origin),
    reachable_states: [...perSeed.values()].reduce((a, b) => a + b.states, 0),
    frames: [...frames].sort(),
    choices: [...choices].sort(),
    options: [...options.entries()].sort((a, b) => (a[0] < b[0] ? -1 : 1)),
    terminals: [...terminals.entries()].sort(),
    per_seed: Object.fromEntries([...perSeed.entries()].sort()),
    errors,
  };
  fs.writeFileSync(out, JSON.stringify(report, null, 1));
  console.log(JSON.stringify({
    states: report.reachable_states,
    frames: report.frames.length,
    choices: report.choices.length,
    options: report.options.length,
    terminals: report.terminals.length,
    errors: report.errors.length,
    per_seed: report.per_seed,
  }, null, 1));
}

main().catch((e) => { console.error(e); process.exit(1); });
