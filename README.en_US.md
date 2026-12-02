[简体中文](README.md)

# Re:LieF ~DeaR YoU~ · AI Passport

A non-commercial offline visual-novel reader for AI Passport, built from the REDMI Watch 5 port by xuanyide01 at commit 503c43c7e3a16dc60640fd6c9a097c6ff3965600.

## What this release contains

- Complete 115-node story, 24,880 frames (24,879 text frames plus one OP marker), eight choice nodes, four character routes and four endings, plus five extra episodes.
- 101 chapter records (91 story chapters and 10 memory entries), 149 all-age CG groups and 165 R18 CG groups.
- A single 16 px Chinese font and the r14 image tier. This build intentionally has no OP video and no music.
- Save and load, history, chapter preview, CG gallery and settings.

## Age settings and known limitation

- All-age mode is the default. R18 mode is available only after an explicit toggle in Settings.
- During normal story playback, all-age mode skips adult scenes and still reaches the same endings. R18 CG and H-recall menu entries are hidden outside R18 mode.
- Known limitation: the all-age chapter-preview list still lists five main-story adult chapters and can open them directly. This release does not claim to block all adult content. Do not open those chapter entries if you want an all-age-only experience.

## Controls

- On the title page, use Up and Down to move and OK to confirm.
- In the reader, tap Up, Down or OK to advance. Hold Up to fast-forward and release to stop. Hold Down to toggle auto-read. Hold OK for the in-game menu.
- At a choice, use Up and Down to move and OK to confirm.
- The in-game menu provides save, load, history, settings and return to title.
- In the gallery, use Up and Down to move. Short OK opens a CG, chapter or memory. Long OK returns.

## Build

Requirements: ESP-IDF 5.5.3 and the 8 MiB AI Passport target. The content pack is not part of this repository.

Set RELIEF_CONTENT_DIR to a directory containing the authorized pack files:

- relief_script.bin: SHA-256 69844b5fe479a2223920d901e89b327d0d456733198979fd6b69fce779f6b142
- relief_images.bin: SHA-256 ea10b4883a38f17639b0ecdacef5da32dbe60779b14a8a8934bfded0087e97c3

Then build and merge the image:

    export RELIEF_CONTENT_DIR=/path/to/authorized/relief-pack
    ./tools/validate.sh --firmware

CMake checks both hashes before compiling. On Windows, an activated ESP-IDF PowerShell can run the equivalent idf.py build, idf.py merge-bin and python tools/verify_firmware.py steps; ESP-IDF 5.5.3 does not support its bash wrapper under Git Bash.

## Verification

- The installed r14 app was verified on one AI Passport device as an app-only write at 0x10000. App SHA-256: 2ea15fc4615a306c0cf1c1beb92600d5a6dd414b4d2f1907924f9a044a6af417.
- Device checks covered the title, Chinese text, paging, the first choice, save/load and CG gallery navigation. Four full routes and all endings were tested with the production pack and VM on the host, not played to completion on the device.
- The release merged image is 8,106,016 bytes, SHA-256 1d6294e4f473708085611e9c6ee356412ccf0b64fbf906f584e39e32304e4f9a. Its app segment is the verified r14 app; its bootloader and partition table were not written during the app-only device test.
- Flashing the merged image at 0x0 writes 0xFF over the NVS and PHY regions and can erase existing saves and settings. The app-only update at 0x10000 preserves them.
- The in-app version label still reads 0.1.0-relief-r9-full-t5g; it is a cosmetic label from the r14 build.

## Source and rights

The reader source in this repository is covered by the AI Passport MIT license. The Re:LieF script, images, characters and music are rights of RASK / HIKARI FIELD. The upstream conversion repository has no license file.

The official RASK / HIKARI FIELD derivative-works statement prohibits distributing or using images and video extracted from the game files, and prohibits quoting, copying or using the script; it allows non-commercial gameplay screenshots and official-site images and encourages non-profit fan works. The content pack and the full firmware are therefore not authorized for redistribution without explicit permission from the rights holders. This branch does not contain the content pack.

See docs/relief-third-party-notices.md for the full provenance and the cover source.
