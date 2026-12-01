#pragma once
#include <stdint.h>
#include <stddef.h>
typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef uint32_t TickType_t;
typedef void *TaskHandle_t;
#define pdPASS 1
#define pdTRUE 1
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))

/* 宿主近似：与 ESP-IDF 同名的临界区，用原子自旋实现。 */
typedef struct { volatile int locked; } portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED {0}
#define portENTER_CRITICAL(m)     do { while (__atomic_test_and_set(&(m)->locked, __ATOMIC_ACQUIRE)) {} } while (0)
#define portEXIT_CRITICAL(m) __atomic_clear(&(m)->locked, __ATOMIC_RELEASE)
