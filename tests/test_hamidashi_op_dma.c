// tests/test_hamidashi_op_dma.c -- Two-strip OP DMA ownership and frame-order test.
#include "air_op_dma.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    bool active;
    bool fail_begin;
    bool fail_submit;
    int fail_submit_after;
    int fail_decode_frame;
    int last_decoded;
    int decode_calls;
    int submit_calls;
    int drain_calls;
    int release_calls;
    const uint16_t *busy_ptr[2];
    int pending[32];
    int pending_head, pending_tail;
    int outstanding;
    int errors;
} fake_io_t;

static bool fake_begin(void *ctx)
{
    fake_io_t *io = (fake_io_t *)ctx;
    if (io->fail_begin) return false;
    io->active = true;
    return true;
}

static bool fake_decode(void *ctx, uint16_t image_index, uint16_t *canvas)
{
    fake_io_t *io = (fake_io_t *)ctx;
    const int frame = (int)image_index;
    io->decode_calls++;
    if (io->fail_decode_frame == frame) return false;
    io->last_decoded = frame;
    for (int y = 30; y < 210; ++y) {
        for (int x = 0; x < 320; ++x) {
            canvas[(size_t)y * 320 + x] = (uint16_t)((frame * 131 + y * 17 + x) & 0xFFFF);
        }
    }
    return true;
}

static int slot_of(fake_io_t *io, const uint16_t *ptr)
{
    for (int i = 0; i < 2; ++i) {
        if (io->busy_ptr[i] == ptr) return i;
    }
    return -1;
}

static bool fake_submit(void *ctx, int y, int rows, const uint16_t *pixels)
{
    fake_io_t *io = (fake_io_t *)ctx;
    if (!io->active) io->errors++;
    if (rows != AIR_OP_STRIP_ROWS || y < 30 || y + rows > 210 || (y - 30) % rows != 0) io->errors++;
    if (io->outstanding >= AIR_OP_DMA_BUFFERS) io->errors++;
    if (io->fail_submit && io->submit_calls >= io->fail_submit_after) return false;
    bool used = false;
    for (int i = 0; i < 2; ++i) if (io->busy_ptr[i] == pixels) used = true;
    if (used) io->errors++;
    if (slot_of(io, pixels) < 0) {
        int slot = io->busy_ptr[0] ? 1 : 0;
        io->busy_ptr[slot] = pixels;
    }
    const int frame = io->last_decoded;
    for (int row = 0; row < rows; ++row) {
        for (int x = 0; x < 320; ++x) {
            const uint16_t want = (uint16_t)((frame * 131 + (y + row) * 17 + x) & 0xFFFF);
            const uint16_t raw = pixels[(size_t)row * 320 + x];
            const uint16_t got = (uint16_t)((raw >> 8) | (raw << 8));
            if (got != want) { io->errors++; row = rows; break; }
        }
    }
    const int slot = slot_of(io, pixels);
    io->pending[io->pending_tail++ % 32] = slot;
    io->outstanding++;
    io->submit_calls++;
    return true;
}

static bool fake_drain(void *ctx, unsigned transfers, uint32_t timeout_ms)
{
    (void)timeout_ms;
    fake_io_t *io = (fake_io_t *)ctx;
    io->drain_calls++;
    for (unsigned i = 0; i < transfers; ++i) {
        if (io->outstanding <= 0) return false;
        const int slot = io->pending[io->pending_head++ % 32];
        io->busy_ptr[slot] = NULL;
        io->outstanding--;
    }
    return true;
}

static bool fake_release(void *ctx)
{
    fake_io_t *io = (fake_io_t *)ctx;
    io->release_calls++;
    if (io->outstanding != 0) io->errors++;
    io->active = false;
    return true;
}

int main(void)
{
    static uint16_t canvas[320 * 240];
    static air_op_dma_t dma;
    const air_op_t op = { .first_image = 100, .count = 177, .fps = 2, .duration_ms = 89690 };
    fake_io_t io;
    memset(&io, 0, sizeof(io));
    const air_op_dma_io_t io_cb = {
        .ctx = &io, .begin = fake_begin, .decode = fake_decode,
        .submit = fake_submit, .drain = fake_drain, .release = fake_release,
    };
    if (!air_op_dma_begin(&dma, &op, 100, canvas, &io_cb)) return 1;
    if (!air_op_dma_active(&dma) || air_op_dma_fault(&dma)) return 1;
    if (io.decode_calls != 2 || io.last_decoded != 101) return 1;
    if (air_op_dma_submitted(&dma) != 0 || air_op_dma_prepared(&dma) != 1) return 1;
    if (air_op_dma_strips_submitted(&dma) != 15 || air_op_dma_frames_submitted(&dma) != 1) return 1;
    if (!air_op_dma_advance(&dma, 1)) return 1;
    if (air_op_dma_submitted(&dma) != 1 || air_op_dma_prepared(&dma) != 2) return 1;
    if (air_op_dma_frames_submitted(&dma) != 2 || air_op_dma_strips_submitted(&dma) != 30) return 1;
    if (!air_op_dma_advance(&dma, 2)) return 1;
    if (air_op_dma_submitted(&dma) != 2 || air_op_dma_prepared(&dma) != 3) return 1;
    if (!air_op_dma_advance(&dma, 10)) return 1;
    if (air_op_dma_submitted(&dma) != 10 || air_op_dma_prepared(&dma) != 11) return 1;
    if (air_op_dma_frames_submitted(&dma) != 4) return 1;
    if (!air_op_dma_end(&dma, 200) || air_op_dma_active(&dma)) return 1;
    if (io.outstanding != 0 || io.errors != 0 || io.release_calls != 1) return 1;
    printf("OP DMA sequence: frames 0,1,2,10 submitted; decode=%d submits=%d drains=%d\n",
           io.decode_calls, io.submit_calls, io.drain_calls);

    // Decode failure: keep old frame, no fault; caller drains and releases cleanly.
    memset(&io, 0, sizeof(io));
    io.fail_decode_frame = 101;
    if (!air_op_dma_begin(&dma, &op, 100, canvas, &io_cb)) return 1;
    if (air_op_dma_advance(&dma, 1)) return 1;
    if (air_op_dma_fault(&dma)) return 1;
    if (air_op_dma_decode_failures(&dma) == 0) return 1;
    if (!air_op_dma_end(&dma, 200) || air_op_dma_active(&dma) || io.outstanding != 0) return 1;

    // Submit failure: fault is reported and drain/release still succeeds.
    memset(&io, 0, sizeof(io));
    io.fail_submit = true;
    io.fail_submit_after = 17;
    if (!air_op_dma_begin(&dma, &op, 100, canvas, &io_cb)) return 1;
    if (air_op_dma_advance(&dma, 1)) return 1;
    if (!air_op_dma_fault(&dma)) return 1;
    if (!air_op_dma_end(&dma, 200) || air_op_dma_active(&dma) || io.outstanding != 0) return 1;

    // Claim failure: no active state and no release required.
    memset(&io, 0, sizeof(io));
    io.fail_begin = true;
    if (air_op_dma_begin(&dma, &op, 100, canvas, &io_cb)) return 1;
    if (air_op_dma_active(&dma) || air_op_dma_fault(&dma)) return 1;
    printf("OP DMA failure paths: decode failure, submit fault, claim failure PASS\n");
    return 0;
}
