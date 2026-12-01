// main/aoitori/aoitori_app.h —— 状态机与按键语义。
#pragma once

#include "aoitori_input.h"
#include "aoitori_pack.h"

#include <stdbool.h>
#include <stdint.h>

bool aoi_app_init(aoi_pack_t *pk, const char *pack_err);
void aoi_app_shutdown(void);
void aoi_app_key(const aoi_key_t *key);
void aoi_app_tick(uint32_t elapsed_ms);
bool aoi_app_flush(void);
void aoi_app_force_stop(void);
uint32_t aoi_app_idle_ms(void);
bool aoi_app_busy(void);
