#pragma once
#include <stdio.h>
#include "esp_err.h"

#define ESP_RETURN_ON_FALSE(cond, err_code, tag, fmt, ...) \
    do { if (!(cond)) { fprintf(stderr, "E %s: " fmt "\n", tag, ##__VA_ARGS__); return err_code; } } while (0)

#define ESP_RETURN_ON_ERROR(x, tag, fmt, ...) \
    do { esp_err_t e_ = (x); if (e_ != ESP_OK) { fprintf(stderr, "E %s: " fmt "\n", tag, ##__VA_ARGS__); return e_; } } while (0)

#define ESP_GOTO_ON_FALSE(cond, err_code, label, tag, fmt, ...) \
    do { if (!(cond)) { fprintf(stderr, "E %s: " fmt "\n", tag, ##__VA_ARGS__); ret = err_code; goto label; } } while (0)

#define ESP_GOTO_ON_ERROR(x, label, tag, fmt, ...) \
    do { esp_err_t e_ = (x); if (e_ != ESP_OK) { fprintf(stderr, "E %s: " fmt "\n", tag, ##__VA_ARGS__); ret = e_; goto label; } } while (0)
