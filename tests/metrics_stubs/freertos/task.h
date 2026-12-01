#pragma once
#include "freertos/FreeRTOS.h"
unsigned uxTaskGetStackHighWaterMark(TaskHandle_t h);
TaskHandle_t xTaskGetHandle(const char *name);
