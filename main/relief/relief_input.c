#include "relief_input.h"

void relief_input_init(relief_input_t *in)
{
    if (!in) return;
    in->have_pending = false;
}

bool relief_input_process(relief_app_t *app, relief_input_t *in)
{
    if (!in || !in->have_pending) return true;
    if (!relief_app_key(app, &in->pending)) return false;
    in->have_pending = false;
    return true;
}
