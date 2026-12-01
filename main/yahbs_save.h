// main/yahbs_save.h —— 版本化存读档、设置与鉴赏解锁（NVS，CRC/长度/包身份绑定）。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define YAHBS_SLOT_COUNT 5
#define YAHBS_AUTO_SLOT 4
#define YAHBS_CG_BYTES 2
#define YAHBS_VAR_BYTES 24

typedef struct {
    uint8_t scene;
    uint32_t pc;
    uint16_t page;
    uint16_t page_off;
    char night[YAHBS_VAR_BYTES];
    char skin[YAHBS_VAR_BYTES];
    int32_t bg;
    int32_t fig[3];
    int32_t bgm;
    bool rain;
    uint8_t font_px;
    uint8_t master;
    uint16_t unlock[YAHBS_CG_BYTES];
    uint32_t elapsed_ms;
} yahbs_save_t;

bool yahbs_save_init(void);
bool yahbs_save_write(int slot, const yahbs_save_t *st, char *err, size_t errlen);
bool yahbs_save_read(int slot, yahbs_save_t *st, char *err, size_t errlen);
bool yahbs_save_exists(int slot);
bool yahbs_save_erase(int slot);

bool yahbs_settings_load(uint8_t *font_px, uint8_t *master);
bool yahbs_settings_store(uint8_t font_px, uint8_t master);

bool yahbs_unlock_load(uint16_t *bits);
bool yahbs_unlock_save(const uint16_t *bits);
bool yahbs_unlock_mark(uint32_t asset, uint16_t *bits, char *err, size_t errlen);
int yahbs_unlock_index(uint32_t asset);   // -1 if the asset is not a CG
