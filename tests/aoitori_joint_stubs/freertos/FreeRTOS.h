#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stddef.h>
typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef uint32_t TickType_t;
typedef HANDLE TaskHandle_t;
typedef SRWLOCK portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED SRWLOCK_INIT
#define portENTER_CRITICAL(m) AcquireSRWLockExclusive(m)
#define portEXIT_CRITICAL(m) ReleaseSRWLockExclusive(m)
#define pdPASS 1
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
