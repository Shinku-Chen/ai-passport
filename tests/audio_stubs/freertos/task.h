#pragma once
static inline void vTaskDelay(unsigned ticks) { (void)ticks; }
static inline BaseType_t xTaskCreate(void (*fn)(void *), const char *name, unsigned stack,
                                     void *arg, unsigned prio, TaskHandle_t *handle) {
    (void)fn; (void)name; (void)stack; (void)arg; (void)prio;
    if (handle) *handle = (void *)1;
    return pdPASS;
}
