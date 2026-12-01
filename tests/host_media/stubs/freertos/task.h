#pragma once
#include "freertos/FreeRTOS.h"
static inline void vTaskDelay(unsigned ticks) { (void)ticks; }
