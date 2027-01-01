// main/air/air_op_dma.c -- OP frame pre-decode and two-strip DMA sequencing.
#include "air_op_dma.h"

#include <string.h>

_Static_assert(AIR_OP_STRIP_BYTES == 7680, "strip bytes");
_Static_assert(AIR_OP_STRIP_COUNT == 15, "strip count");
_Static_assert(AIR_OP_VIDEO_Y + AIR_OP_VIDEO_H == 210, "video window");
_Static_assert(AIR_CANVAS_H == 210, "canvas must cover centered OP window");

static uint16_t bswap16(uint16_t v)
{
    return (uint16_t)((v >> 8) | (v << 8));
}

static bool drain_all(air_op_dma_t *d, uint32_t timeout_ms)
{
    unsigned retries = 8;
    while (d->outstanding) {
        if (d->io->drain(d->io->ctx, 1, timeout_ms)) {
            d->outstanding--;
            continue;
        }
        if (--retries == 0) {
            d->fault = true;
            return false;
        }
    }
    return true;
}

static bool prepare(air_op_dma_t *d, uint16_t frame)
{
    if (!d->io->decode(d->io->ctx,
                       (uint16_t)(d->first_image + frame), d->canvas)) {
        d->decode_failures++;
        d->prepared_valid = false;
        return false;
    }
    d->prepared = frame;
    d->prepared_valid = true;
    return true;
}

static bool submit_prepared(air_op_dma_t *d)
{
    if (!d->prepared_valid) return false;
    for (int i = 0; i < AIR_OP_STRIP_COUNT; ++i) {
        if (d->outstanding >= AIR_OP_DMA_BUFFERS) {
            if (!d->io->drain(d->io->ctx, 1, 200)) {
                d->fault = true;
                return false;
            }
            d->outstanding--;
        }
        const int slot = d->next_slot;
        uint16_t *dst = d->strips[slot];
        const int y = AIR_OP_VIDEO_Y + i * AIR_OP_STRIP_ROWS;
        for (int row = 0; row < AIR_OP_STRIP_ROWS; ++row) {
            const uint16_t *src =
                d->canvas + (size_t)(y + row) * AIR_ART_W;
            uint16_t *out = dst + (size_t)row * AIR_ART_W;
            for (int x = 0; x < AIR_ART_W; ++x) {
                out[x] = bswap16(src[x]);
            }
        }
        if (!d->io->submit(d->io->ctx, y, AIR_OP_STRIP_ROWS, dst)) {
            d->fault = true;
            return false;
        }
        d->outstanding++;
        d->strips_submitted++;
        d->next_slot = (uint8_t)((d->next_slot + 1u) % AIR_OP_DMA_BUFFERS);
    }
    d->submitted = d->prepared;
    d->prepared_valid = false;
    d->frames_submitted++;
    return true;
}

bool air_op_dma_begin(air_op_dma_t *d, const air_op_t *op, uint16_t first_image,
                      uint16_t *canvas, const air_op_dma_io_t *io)
{
    if (!d || !op || op->count == 0 || !canvas || !io ||
        !io->begin || !io->decode || !io->submit ||
        !io->drain || !io->release) {
        return false;
    }
    memset(d, 0, sizeof(*d));
    d->op = op;
    d->first_image = first_image;
    d->canvas = canvas;
    d->io = io;
    if (!io->begin(io->ctx)) return false;
    d->active = true;
    if (!prepare(d, 0) || !submit_prepared(d)) {
        if (!drain_all(d, 200)) {
            d->fault = true;
            return false;
        }
        if (!io->release(io->ctx)) {
            d->fault = true;
            return false;
        }
        d->fault = false;
        d->active = false;
        return false;
    }
    if (op->count > 1) {
        (void)prepare(d, 1);
    }
    return true;
}

bool air_op_dma_advance(air_op_dma_t *d, uint16_t target_frame)
{
    if (!d || !d->active) return false;
    if (d->fault) return false;
    if (!d->op || d->op->count == 0) return true;
    uint16_t target = target_frame;
    if (target >= d->op->count) target = (uint16_t)(d->op->count - 1);
    if (d->frames_submitted && target <= d->submitted) return true;

    if (d->prepared_valid && d->prepared == target) {
        if (!submit_prepared(d)) return false;
    } else {
        if (!prepare(d, target)) return false;
        if (!submit_prepared(d)) return false;
    }
    if (d->submitted + 1 < d->op->count) {
        (void)prepare(d, (uint16_t)(d->submitted + 1));
    }
    return true;
}

bool air_op_dma_end(air_op_dma_t *d, uint32_t timeout_ms)
{
    if (!d || !d->active) return true;
    if (!drain_all(d, timeout_ms)) return false;
    if (!d->io->release(d->io->ctx)) {
        d->fault = true;
        return false;
    }
    d->active = false;
    d->prepared_valid = false;
    return true;
}

bool air_op_dma_active(const air_op_dma_t *d)
{
    return d && d->active;
}

bool air_op_dma_fault(const air_op_dma_t *d)
{
    return d && d->fault;
}

uint16_t air_op_dma_submitted(const air_op_dma_t *d)
{
    return d ? d->submitted : 0;
}

uint16_t air_op_dma_prepared(const air_op_dma_t *d)
{
    return d && d->prepared_valid ? d->prepared : 0;
}

uint32_t air_op_dma_strips_submitted(const air_op_dma_t *d)
{
    return d ? d->strips_submitted : 0;
}

uint32_t air_op_dma_frames_submitted(const air_op_dma_t *d)
{
    return d ? d->frames_submitted : 0;
}

uint32_t air_op_dma_decode_failures(const air_op_dma_t *d)
{
    return d ? d->decode_failures : 0;
}

const uint16_t *air_op_dma_strip(const air_op_dma_t *d, int index)
{
    if (!d || index < 0 || index >= AIR_OP_DMA_BUFFERS) return NULL;
    return d->strips[index];
}
