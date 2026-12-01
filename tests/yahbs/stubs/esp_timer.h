// tests/yahbs/stubs/esp_timer.h —— host monotonic clock for the stage compositor.
#pragma once
#include <stdint.h>
int64_t esp_timer_get_time(void);
