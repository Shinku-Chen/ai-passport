<p align="right"><a href="STATUS.zh_CN.md">简体中文</a> · <strong>English</strong></p>

# Status and evidence (R13 release candidate, 2026-12-02)

This file is the running evidence log. R1-R8 entries below keep the status they
had at the time; the summary and hashes here describe the current R13 candidate
and its release preparation.

| Item | Result |
| --- | --- |
| Source freeze | COMPLETE (R1 source manifest + R6 site bundle: 5 files, 1,680,156 B, SHA-256) |
| Pack build/verify | PASS (3,572,832 B, 71 assets, 1,178 instructions, 849 text units byte-identical) |
| Font coverage | PASS (1,203 code points; 0 missing/blank in 13/16/20 px tables) |
| Host tests | PASS (see list below) |
| Firmware build | PASS (R13 app 4,901,296 B; factory free 3,421,776 B) |
| Merge + slice check | PASS (R13 merged 4,966,832 B; app/bootloader/partition slices byte-identical) |
| Device tests | **PARTIAL** (COM5/R13: three named user-visual items PASS; see the R13 section; other items NOT RUN) |

## Frozen artifacts and hashes

| artifact | bytes | SHA-256 |
| --- | ---: | --- |
| pack | 3,572,832 | `205cb7cb7f5f3a2e84462268943bf3613afaf21bc2aeaf816be18e5b5015d925` |
| app | 4,901,296 | `b851e110835c80263ac6bd8b9e9d87df0b2c54f01dc6fb509fc31062abff2a93` |
| merged | 4,966,832 | `d5a3e8999b802898fb95ce29d2c06815e5eb5dbae44224fc693fc166ca4b3b6c` |
| bootloader | 21,024 | 4325b8aa429925ace2149eb1a85b0ce427a49e683f3649f1829e59d512943c84 |
| partition table | 3,072 | `420931e3f5af072d899b5357c043fd9f283bf165fc9df6113b6d43d82b48a06d` |

Evidence files: delivery audit-r13-20261129 (R13_REPORT.zh_CN.md, DEVICE-R13-COM5-RECORD.zh_CN.md,
firmware-identity-r13.json, layout-r13.log, reader-r13.log, timing-r13.log);
release gate and exact-image logs in the release directory. Earlier R1-R8 evidence
remains under build/r6-* and build/capsule-*.

## Host tests (real code, not mocks of the unit under test)

1. `reader_test`: real pack loader; 849 text units at 16/20 px, byte-exact
   rejoin and width ≤308; 12 choice paths; 828/828 SAY reachable; 6/6 endings;
   save/load round-trip including 20 px and tampered page-anchor rejection.
2. `stage_test`: real TJpgDec + packed strips; all 49 image assets/441 strips
   validated; full-frame comparison with independent Pillow references
   (PSNR 36.43/35.16/37.05/34.77 dB), exact sub-ROI, deterministic repeat,
   candidate rejection leaves the live stage unchanged, broken alpha rejected.
3. `lvgl_stage_test`: **real LVGL 9 PARTIAL draw buffers**. Full 320×180 flush,
   a partial invalidate that leaves pixels outside the rect untouched, and a
   name-tag rectangle preserved above the stage.
4. `audio_test`: **real fixed-point libopus** (17,828 B decoder) + real Ogg owner
   + concurrent BGM/rain/SE, write ACK, stop ACK, 24 kHz/16-bit/mono sink
   contract, non-silent output, no clipping, injected I2S failure surfaces as
   ERROR/fault.
5. `save_test`: version/length/CRC, pack digest, invalid pc, erased slots,
   settings, CG unlock persistence.
6. `input_test`: FIFO order (LONG before RELEASE), overflow/lost-RELEASE
7. rain_test: fixed-seed 50/150 trace at 0/1000/3000/6000 ms, 800 exact rows, bounded raster and inactive negative control.
8. intro_test: CSS ease-out alpha, 1500 ms line delay, 1000+1500*lines blocking, hold and userForward, old-last-delay click edge.
   diagnostics, pending-release mask.

`tools/yahbs/check_font.py`: generated LVGL tables vs Pillow advances after the
LVGL 9 `(adv_w + 8) >> 4` conversion → 0 mismatches for 1,203 glyphs at 13/16/20 px sizes.

## Deliberate implementation choices / gaps

- Rain uses the frozen PIXI 50/150 particles, source texture frames and one-degree container; the 8x40 atlas is a documented sampling approximation. Audio rain/stop commands are unchanged.
- Intro uses the source line delays, CSS ease-out fade, 1000+1500*lines blocking, hold/userForward and 13/16/20 px fonts; source font family and 4em padding are not reproduced.
- Intro typography uses 13/16/20 px with the source `|` line stepping and
  hold/userForward semantics; it is not a CSS-pixel-identical reproduction.
- Fast-forward (hold UP), auto-advance (long DOWN), short UP/DOWN page/sentence navigation, and volume are reader UI additions; the VM/story state remains authoritative.
  source commands.
- `en/` and `zh_TW/` are gated, not translated.
- No OP, voice, Live2D or video was present in the inspected scripts.
- History is a 64-entry in-RAM ring and is not restored by a save (the position,
  text page, variables and stage are).
- Music gallery previews through the ambience channel; no `unlockBgm` commands
  exist in this story, so all 7 tracks are listed.

## Not performed

No COM/port open, no flash/erase, no Git commit/push/merge, no release or
community publish, and no additional workers. Device-only checks (real key
timing, panel rotation/mirroring, panel flush latency, codec output, NVS power
loss, long-run heap) remain
**Unverified** and must be reported as NOT RUN until separately authorized.

## R2 lead-review fixes

| Finding | R2 result |
| --- | --- |
| F1 failed load mutated stage | PASS: candidate stage is validated with `yahbs_stage_validate` and committed only after the audio batch is acknowledged; bad kind / queue-full / real sink failure keep stage, generation, VM, text and NVS unchanged. |
| F2 body before audio ACK | PASS: the VM stops in `YAHBS_VM_AUDIO_WAIT` with a request token bound to channel and asset; body, history, unlock and autosave are published only after the real owner ACK. Decode/format/write/timeout/supersession fail at the original command with the old live state. |
| F3 input loss after dispatch | PASS: the app checks sticky loss before the first dequeue, between dispatches and before tick; after latching it drops the incomplete batch and stops story tick. A lock failure leaves queue/loss/RELEASE untouched. |
| F4 no title BGM | PASS: first title, title return and gallery/music return request `title.mp3` through the same owner; start failure is visible. |

The R2 run also covers the successful path: `load-success` commits only after
the batch ACK and the target background becomes live. See
`lead-review-r2-20261127/app-pending-start.log`, `app-load-pending.log`,
`app-load-success.log`, `app-overflow.log`, `app-title-audio.log`,
`bad-kind.log`, `queue-full.log`, `reader.log`, `stage.log`, `save.log`,
`input.log`, `lvgl-stage.log`.

R2 evidence is `build/capsule-r2/` (810 files with actual source/tool/test
bytes, real `sdkconfig`, `dependencies.lock`, third-party licenses, target
`.su` files and `SHA256SUMS`). The R1 capsule and R1 failing logs remain
unchanged under `build/capsule/` and `lead-review-r1-20261127/`.

Memory accounting, including target `.su` and phase/static estimates, is in
[`MEMORY_ACCOUNTING.md`](MEMORY_ACCOUNTING.md).
## R3 audio generation / cancellation fixes

- A1 **PASS**: `apply_cmd` publishes the new token with old ACKs cleared under the
  owner lock before decoder creation; `chan_open` publishes STARTING only after
  the new decoder exists. A blocked `opus_decoder_create` now leaves
  `req_poll=0`, no body/history/NVS commit and zero new sink writes. The old
  start ACK can never be paired with the new token.
- A2 **PASS**: `yahbs_audio_cancel` records tokens independently of queue space;
  `apply_cmd` rejects canceled queued commands and the audio task cancels an
  already-applied token before filling/writing. After a 5 s load timeout with a
  full queue, releasing the sink leaves the old asset playing; the aborted
  `airport+title` candidate never starts. Restore-enqueue failure is shown in
  the gate reason and is not used as a successful rollback claim.
- Evidence: `lead-audit-r3-20261127/app-stale-start-ack.log`,
  `app-timeout-queue-full.log`, plus the prior F1–F4/pending-start/load-pending/
  load-success/positive/bad-kind/queue-full/overflow logs. All are rc0.
- `MEMORY_ACCOUNTING.md` is corrected: 483/131 are source compilation units,
  not UI objects; UI object/heap is OPEN. Dynamic allocations now list
  `xQueueCreate`, `xTaskCreate`, `opus_decoder_create`, LVGL draw/UI,
  I2S/codec handles, and NVS separately. I2S init stereo TX+RX 11,520 B and mono
  steady TX+RX 5,760 B; static free 156,866 B is not a runtime high-water.

R3 capsule: `build/capsule-r3/` (actual source/config/licenses/`.su`, R3 logs).
R1/R2 capsules and failure logs remain unchanged.

## R4 decode-boundary cancellation

- A3 **PASS**: after `chan_fill/opus_decode` returns and before mix/write,
  `audio_task` rechecks `cancel_requested`; canceled decoded PCM is discarded.
  The real decode barrier run gives `first_sink_nonzero=0`, `asset=-1`,
  `state=IDLE`, `ack=0`, with PC/history/NVS unchanged.
- Pending abandonment paths now call the same token cancellation: input loss,
  return-to-title, and gate/transaction failure. `input-loss-pending` and
  `return-title-pending` both return `poll=-1`, gate/title with no late candidate.
- The audio owner also has a positive “cancel after a sink block was accepted”
  boundary test: the already-written block is not rewound, but the channel goes
  IDLE and produces no further samples. Normal continuous BGM/rain/SE still pass.
- Evidence: `lead-audit-r4-20261127/app-cancel-during-decode.log`,
  `app-input-loss-pending.log`, `app-return-title-pending.log`, plus A1/A2 and
  R3 F1–F4 logs. All rc0.
- R4 capsule: `build/capsule-r4/` (787 files, actual source/config/licenses/`.su`).
  R1–R3 capsules and failure logs remain unchanged. Device/heap/stack high-water
  remains **NOT RUN**.
## R5 atomic frame admission

A3/after-fill is now a single-lock admission decision:

- cancellation arriving while `opus_decode` is still running sets
  `CANCELED_BEFORE_ADMIT`; the decoded block is discarded and contributes 0
  samples (`app-cancel-during-decode.log`).
- cancellation arriving after admission sets `ALREADY_ADMITTED`; that current
  10 ms block may reach the sink (observed 232 nonzero samples), then the owner
  goes IDLE/ack0 and writes no further block (`app-cancel-after-fill.log`,
  `cancel_state=2`).
- `in_flight` and `cancel_state` are exposed in the status; PLAY ACK still means
  the first successful write for that generation only.
- input-loss and return-title pending tests now release the sink and wait; they
  observe owner stability and no late candidate (`INPUT_LOSS_STABLE`,
  `RETURN_TITLE_STABLE`).

R5 capsule: `build/capsule-r5/` (794 files; actual source/config/licenses/`.su`, A1–A3
and input/title logs). R1–R4 capsules and failure logs remain unchanged. Target
heap/stack/I2S/NVS high-water remains NOT RUN.

## R6 source-derived rain and intro

- Rain now uses the frozen PIXI inputs: foreground 50 / background 150 particles,
  speeds 30/20 source px/s, scales .4/.3, one-degree container rotation, five
  128x640 frames weighted 10:5:2:2:1, and source alpha. Background rain is
  composed after the background and before figures; foreground rain after
  figures. The source PNG, site bundle, atlas generator and independent trace
  generator are frozen under source/site and tools/yahbs.
- The device renderer stays in the 20-row strip buffer. It uses an 8x40 alpha
  atlas and the source spawn/respawn rules with seed 0x59484253 and 16 ms steps.
  tests/yahbs/rain_test.c compares 800 state rows at t=0/1000/3000/6000 ms.
- Intro now uses source line splitting, 1500 ms per-line delay, the CSS
  cubic-bezier(0,0,.58,1) ease-out fade, the 1000+1500*lines blocking timer,
  hold and userForward. The old-last-delay click edge is preserved. A real
  13 px Noto sans subset was added; device 13/16/20 maps to source
  small/medium/large but is a legibility mapping, not pixel equality.
- Real app audit at build/audit-r6-20261127: source start intro reached with
  3 lines and 16 px; 13/16/20 px labels applied; at 750 ms line0 opacity 175 and line1 opacity 0; rain
  stage changed 1,609 framebuffer pixels, active counts 50/150, tick advanced,
  then stop made rain inactive.
- Host gate: 8 groups PASS. R6 build: app 4,896,624 B, merged 4,962,160 B,
  factory free 3,423,920 B. Device tests remain NOT RUN.

Limits: the source font family is unavailable; intro horizontal padding and
line width use a 296 px readability layout rather than source 4em padding. The
rain atlas and fixed-seed PRNG are documented approximations, not PIXI
pixel-by-pixel reproduction. Source random choices vary per browser run.

## R8 interactive closure

- Music gallery now uses a STOP/ACK/START transaction on the ambience channel; a failed or timed-out stop keeps the old track and never starts a replacement. Rapid selection updates the target only after the active stop; leaving waits for the stop ACK.
- Reading controls: short UP previous page/sentence with save+history snapshots, short DOWN next page/sentence, long UP hold fast-forward (release stops, choices/menus/load/end stop), long DOWN auto (choice pause/resume; menu/load/back/end/error cancel), long OK menu unchanged.
- Title art is drawn directly; the opaque centered logo mark no longer covers the source title/English name. Host idle title framebuffer across 30 ticks has 0 changed pixels.
- Host evidence: app_paths 12 paths/8126 visible SAY/462 audio wiring requests/0 failures; app_interaction title/music/keys/auto/FF 0 failures; real fixed-point libopus music owner 0 failures.
- New C3 candidate: app 4,899,152 B 3590506e76ea037e7c3f9701221188a46e5f3ad5a88c4d032178f2447caba4ff; full 4,964,688 B 238b41acb79fc01acb06e2e1c91864415055a97b67b48503c546eb9d532fad53; pack unchanged 205cb7cb7f5f3a2e84462268943bf3613afaf21bc2aeaf816be18e5b5015d925.
- R8 is NOT flashed; Device remains NOT RUN for this candidate. R6 remains the device-resident version.

