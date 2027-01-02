#pragma once

#include "FreeRTOS.h"

unsigned uxTaskGetStackHighWaterMark(void *task);
BaseType_t xTaskCreate(void (*fn)(void *), const char *name, uint32_t stack, void *arg, int prio, TaskHandle_t *out);
void vTaskDelay(unsigned ticks);
