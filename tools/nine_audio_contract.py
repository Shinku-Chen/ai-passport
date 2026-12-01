#!/usr/bin/env python3
"""Source contract for the R6 48 kHz stereo I2S channel-mask fix.

This does not replace a device run. It pins the actual esp_codec_dev policy
used by bsp_audio_set_format: mask 0 means all channels, mask 0x1 means one
active slot (mono), and a stereo 48 kHz stream must use 0x3/STEREO.
"""
from __future__ import annotations
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[1]
BSP = (ROOT / "components/bsp/src/bsp_audio.c").read_text(encoding="utf-8")
I2S = (ROOT / "managed_components/espressif__esp_codec_dev/platform/audio_codec_data_i2s.c").read_text(encoding="utf-8")
TYPES = (ROOT / "managed_components/espressif__esp_codec_dev/include/esp_codec_dev_types.h").read_text(encoding="utf-8")

assert ".channel_mask = 0," in BSP, "bsp_audio must pass channel_mask 0"
assert "ESP_CODEC_DEV_MAKE_CHANNEL_MASK(0)," not in BSP, "fixed mono mask must be gone"
assert re.search(r"if \(fs->channel_mask == 0\).*?for \(int i = 0; i < fs->channel; i\+\+\).*?channel_mask \|= ESP_CODEC_DEV_MAKE_CHANNEL_MASK\(i\)", I2S, re.S), "driver must auto-fill masks when 0"
assert "return fs->channel;" in I2S and "channel++" in I2S, "driver must count active mask bits"
assert "I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(slot_bits, active_channel)" in I2S, "slot mode follows active channels"
assert "default filter all channels" in TYPES

# Mirror the actual driver rules for the two track shapes in the R5/R6 pack.
def derive(channel: int, mask: int) -> tuple[int, int]:
    if channel == 1:
        channel, mask = 2, 1
    if mask == 0:
        mask = sum(1 << i for i in range(channel))
    active = 0
    m = mask
    while m:
        active += m & 1
        m >>= 1
    return mask, active

mono_mask, mono_active = derive(1, 0)
stereo_mask, stereo_active = derive(2, 0)
old_mask, old_active = derive(2, 1)
assert (mono_mask, mono_active) == (0x1, 1)
assert (stereo_mask, stereo_active) == (0x3, 2)
assert (old_mask, old_active) == (0x1, 1)

# The two source tracks are 48 kHz/2ch; show why mono changes wall time.
samples = 14_978_304
bytes_stereo = samples * 2 * 2
assert bytes_stereo == 59_913_216
assert abs(bytes_stereo / (48_000 * 4) - 312.048) < 0.001
assert abs(bytes_stereo / (48_000 * 2) - 624.096) < 0.001
print("PASS audio channel contract: mono mask=0x1/1 slot, stereo mask=0x3/2 slots")
print("PASS stereo bytes=%d, 48k stereo=312.048s, mono-consumption=624.096s" % bytes_stereo)