#pragma once

#include "ginka_save.h"

#include "nvs.h"

typedef struct {
    nvs_handle_t handle;
    bool opened;
} ginka_nvs_ctx_t;

bool ginka_nvs_store_init(ginka_store_t *store, ginka_nvs_ctx_t *ctx);
void ginka_nvs_store_deinit(ginka_nvs_ctx_t *ctx);
