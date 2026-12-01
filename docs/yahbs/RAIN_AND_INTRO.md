<p align="right"><strong>English</strong> · <a href="RAIN_AND_INTRO.zh_CN.md">简体中文</a></p>

# Source-derived rain and intro behavior (R6)

This note records the WebGAL/PIXI inputs used by the YAHBS port. The target is
ESP32-C3, 8 MiB flash, no PSRAM, 320x180 reading stage. The source is the
Simplified-Chinese story at https://gal.bigfatfish.cc/; the site bundle is
frozen under source/site in the delivery directory.

## Frozen evidence

    file                  bytes       SHA-256
    index.js              1,567,770   53aa6a9420802cd7f21b41e19f433b7d49e7faf7e7380af87cd1214792994323
    initRegister.js       6,183       ac7cf1f6912a1c7c6ee78ac7d829bcedf6af178f2db9e86e1e67dfbfb8ef63a0
    index.css             47,833      ea9ea5a2be73a70eb62a83976394862149755450ca84d20870d76b6192299cb7
    rain-Bd8ZRQ7x.png     37,390      e0935c5335c65986437f2c2e0e7c7cdc3c6bd1e603edf6acf6bf8d232331bb4a
    index.html            20,980      eed7256bac049a79ec938b8b17298a2f86c55c71a2c592a762e45201e3ada3b9

The rain registration in initRegister.js is:

    F("rain", {
      fg: () => O("rain-foreground-ticker", "foreground", 30, 50, .4, 1),
      bg: () => O("rain-background-ticker", "background", 20, 150, .3, 1)
    });

O has the signature (tickerKey, layer, speed, count, baseScale, angle). The
literal values mean foreground count 50, speed 30 source px/s, base scale .4;
background count 150, speed 20, base scale .3; both angle 1. PIXI angle is in
degrees (rotation is radians), so the actual tilt is 1 degree, not 1 radian.

## Rain source and device mapping

- Source stage 2560x1440; texture 640x640 RGBA = five 128x640 frames with
  weights 10:5:2:2:1; source alpha maximum 134/255.
- Initial particle: scale = baseScale * random(.5..1);
  alpha = random(.5..1); vy = random(.8..1.2) * speed;
  x = random * containerWidth; y = random * containerHeight.
- Frame is selected by weight before scale/position. A tick only advances
  y += vy * delta. Respawn when y - spriteHeight/2 > containerHeight:
  x random, y = -random*50 - spriteHeight, then new frame/scale/alpha/vy.
- Source layers: backgroundEffectsContainer z=1, figures z=2,
  foregroundEffectsContainer z=3. Background rain is behind figures and
  foreground rain is above them.
- pixiPerform:rain starts the effect; pixiInit unmounts it. The rain audio
  remains controlled separately by playEffect:rain.mp3 -id=rain and
  playEffect:none -id=rain.

The source stage is exactly 8x the reading stage. With 1 degree the rotated
container is 323.09 x 185.55 device pixels. The device keeps the source center,
pivot, local coordinates, 50/150 counts, speeds divided by 8, scale/alpha
distributions, weighted frames and respawn rule. Because the source random
stream is not observable, the device fixes seed 0x59484253 and steps at 16 ms.
tools/yahbs/rain_reference.py independently emits the integer trace at
t=0,1000,3000,6000 ms; tests/yahbs/rain_test.c compares all 800 rows.

The renderer stays inside the existing 20-row strip buffer and does not keep a
full RGB565 frame. The source alpha is box-filtered to an 8x40 alpha atlas
(tools/yahbs/rain_atlas.py, main/yahbs_rain_frames.c). This is a sampling
approximation, not a claim of pixel equality with PIXI GPU bilinear sampling.

## Intro source and device mapping

index.css sets #root to 2560x1440 and font-size:160%; with body default 16 px
the root base is 25.6 px. The intro sizes are small 280% (71.68 source px,
8.96 at 1/8), medium 350% (89.6, 11.2), large 420% (107.52, 13.44). The device
uses 13/16/20 px as a readability mapping, not a pixel-equivalent claim. The
source font resource-hao/WebgalUI is not in the frozen assets, so the port uses
the existing Noto Sans SC 13/16/20 subsets and records this limitation.

The source perform uses delayTime=1500 ms; splits on unescaped |; sets line i
animationDelay=1500*i; .fadeIn is opacity 0 to 1 over 1.5 s ease-out; blocking
ends at 1000 + 1500*lineCount. hold keeps the perform after that timer.
userForward uses delay 99999999, forces hold, sets every delay to 0 on the
first interaction and unmounts on the second.

On a normal/hold interaction the source checks the old last-line delay: zero
unmounts immediately; otherwise it subtracts 1500 ms from the remaining b and
schedules the end. Thus three early clicks are needed for a three-line hold
intro, while a normal three-line intro can end on its adjusted timer after two
clicks. The R6 state machine follows that edge, not the false shortcut that
zeros all delays means immediate unmount.

The app uses one LVGL label per line for independent opacity, the CSS ease-out
table sampled at 1/32, black full-screen background and white text. It keeps a
296 px reading width and 22 px top inset for CJK legibility, so source 3em/4em
padding is not reproduced pixel-for-pixel.

## Verification

    CC=<gcc> REFS=<stage_ref> ./tools/yahbs/host_tests.sh

The host gate includes the reader closure, 441 strip references, real LVGL 9
PARTIAL framebuffer, fixed-point libopus owner, save, input, the 800-row rain
trace and intro alpha/delay/hold/userForward. build/audit-r6-20261127 reaches
the real source start intro: at 750 ms line0=175 and line1=0; it then applies a
rain stage and verifies app framebuffer changes, 50/150 counts, active tick
advancement and stop.

