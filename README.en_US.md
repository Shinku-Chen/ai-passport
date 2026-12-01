# 9-nine-: NewEpisode — AI Passport reader

This is the release source for the FoloToy AI Passport 9-nine- NewEpisode
port, tag `v1.0.0-nine-newepisode` on branch
`release/nine-newepisode-20261201`. It is the source used to build
`FoloToy-AI-Passport-full.bin` in the GitHub Release. It is not the
yukiiro/Episode 4 release and does not include yukiiro assets or diagnostic
builds.

## Upstream

- Upstream port: https://github.com/xuanyide01/9-nine-rw5
- Fixed commit: `236d37ebd60a217b57f1d85b5bcfdf59e77357c7`
- Project: `nine-newepisode-rw5` (standard, not lite)
- The fixed upstream commit has no explicit LICENSE file; see Rights.

## Build

- ESP-IDF 5.5.3, ESP32-C3, 8 MB flash, no PSRAM.
- Use the NewEpisode assets under `assets/nine/newepisode` only.
- The app descriptor is fixed to `v1.0.0-nine-newepisode` in
  `CMakeLists.txt`, so a source archive without `.git` still reports the
  release version.
- Build from the repository root:

  ```sh
  idf.py set-target esp32c3
  idf.py build
  ```

- To build and verify the merged image with the repository gate:

  ```sh
  ./tools/validate.sh --firmware
  ```

  This app-only source snapshot does not include the host-test tree; use
  `--firmware` for the release gate.
- On Windows, ESP-IDF 5.5.3 `export.sh` rejects MSys/Mingw. Run from a
  PowerShell IDF 5.5.3 environment, or put a wrapper that clears
  `MSYSTEM`/`MINGW_PREFIX` before `idf.py` in `PATH`. This repository does
  not ship a machine-specific wrapper.
- `managed_components/` is restored from `dependencies.lock`; it is not
  committed.

## Firmware and data

- `FoloToy-AI-Passport-full.bin` is the merged image; flash it at `0x0`.
- The full image contains `0xFF` in the NVS and PHY regions. A first full
  flash may overwrite settings and saves.
- An app-only update at `0x10000` preserves the existing bootloader,
  partition table and NVS, but only for a compatible board.
- `FoloToy-AI-Passport.bin` is the application-only image, not a full
  firmware.

## Validation scope

The release uses the project's existing build and host evidence; see
`RELEASE-NOTES.md` in the release assets. Device acceptance was performed on
the prior frozen candidate. The release build changes only the version
descriptor and build metadata unless the release notes state otherwise. All
branches, long-run stability and power-loss recovery were not comprehensively
tested.

## Rights

The fixed upstream commit has no explicit LICENSE file. Program code, script,
images, music/video and font rights remain with their original/upstream
authors. This release is distributed with the project owner's confirmed
authorization for this release; do not assume rights for other uses. The AI
Passport framework code is MIT. Third-party notices are in `licenses/`.
Do not publish local device logs, NVS data or private paths as source.
