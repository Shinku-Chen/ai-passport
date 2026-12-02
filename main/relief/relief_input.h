// Serialized input pump shared by the production input task and host tests.
#pragma once
#include "relief_app.h"

typedef struct {
    relief_key_t pending;
    bool have_pending;
} relief_input_t;

void relief_input_init(relief_input_t *in);
// Consume at most one pending event. Returns false when the LVGL lock was busy;
// the caller must retain the same event and retry (FIFO, exactly once).
bool relief_input_process(relief_app_t *app, relief_input_t *in);
