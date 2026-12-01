// tests/yahbs/stubs/esp_rom_crc.h
#pragma once
#include <stdint.h>
uint32_t esp_rom_crc32_le(uint32_t crc, const void *buf, uint32_t len);
