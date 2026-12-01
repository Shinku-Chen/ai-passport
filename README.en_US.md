[简体中文](README.md)

# GINKA for AI Passport

Years after a girl named Ginka vanished during a summer festival, Ryusei returns to the island where they grew up. When he meets a girl who looks just like her, he begins to piece together what happened that summer.

This unofficial Galgame reader brings the complete illustrated story from the REDMI Watch 5 port to the 320×240 AI Passport. It includes 38 chapters, START, NEXT and AFTER, four branching endings, chapter previews, and an EXTRA gallery with 32 groups and 134 CG variants. The experimental 160×90 media profile fits the complete story on 8 MiB of flash. The source port uses illustrations and text. The AI Passport edition likewise has no music, voice acting or video.

## Playing

- Use UP and DOWN to move through menus and OK to confirm.
- In the story, tap UP to advance and hold UP to fast-forward. Release UP or reach a choice to stop. Use UP and DOWN to highlight a choice, then tap OK.
- Hold OK in the reader to open its menu, including save and load. In EXTRA, tap OK to open a CG or change its variant and hold OK to go back.
- Finish START to unlock NEXT, then finish NEXT to unlock AFTER. Chapter previews leave route unlocks untouched.

The frozen device candidate completed START → NEXT → AFTER and returned to the title on hardware. The four branching endings were reached in host tests. The development edition used a different content identity. Its saves stay unavailable to the complete edition even when the flash partitions and save bytes are preserved.

## Source and local build

Use ESP-IDF 5.5.3 with an ESP32-C3 AI Passport and 8 MiB flash. Set the `GINKA_CONTENT_PACK` environment variable to the absolute path of the authorized complete 160×90 pack, then run `./tools/validate.sh --firmware`. CMake checks SHA-256 `0e7afc2a931b9a3d19bdeb1c7cc07d6102e9fcbef029a3cbfee74a90785fed94`. The game pack is a separate input. See the third-party notices before sharing any asset or firmware.

[AI Passport source branch](https://github.com/Shinku-Chen/ai-passport/tree/release/ginka-20261202) · [Pinned REDMI Watch 5 port v0.1.2](https://github.com/xuanyide01/ginka-rw5/tree/300318d7d1077f634babe7cb2420ea16bb2db7ca) · [Third-party notices](docs/ginka-third-party-notices.md)
