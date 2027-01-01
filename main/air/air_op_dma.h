// main/air/air_op_dma.h -- OP frame preparation and two-strip DMA ownership.
#pragma once

#include "air_image.h"
#include "air_pack.h"

#include <stdbool.h>
#include <stdint.h>

#define AIR_OP_VIDEO_Y 30
#define AIR_OP_VIDEO_H 180
#define AIR_OP_STRIP_ROWS 12
#define AIR_OP_STRIP_COUNT (AIR_OP_VIDEO_H / AIR_OP_STRIP_ROWS)
#define AIR_OP_STRIP_PIXELS (AIR_ART_W * AIR_OP_STRIP_ROWS)
#define AIR_OP_STRIP_BYTES (AIR_OP_STRIP_PIXELS * 2)
#define AIR_OP_DMA_BUFFERS 2

typedef struct {
    void *ctx;
    bool (*begin)(void *ctx);
    bool (*decode)(void *ctx, uint16_t image_index, uint16_t *canvas);
    bool (*submit)(void *ctx, int y, int rows, const uint16_t *pixels);
    bool (*drain)(void *ctx, unsigned transfers, uint32_t timeout_ms);
    bool (*release)(void *ctx);
} air_op_dma_io_t;

typedef struct {
    const air_op_t *op;
    uint16_t first_image;
    uint16_t *canvas;
    const air_op_dma_io_t *io;
    uint16_t prepared;
    uint16_t submitted;
    uint8_t outstanding;
    uint8_t next_slot;
    bool active;
    bool prepared_valid;
    bool fault;
    uint32_t strips_submitted;
    uint32_t frames_submitted;
    uint32_t decode_failures;
    _Alignas(4) uint16_t strips[AIR_OP_DMA_BUFFERS][AIR_OP_STRIP_PIXELS];
} air_op_dma_t;

bool air_op_dma_begin(air_op_dma_t *d, const air_op_t *op, uint16_t first_image,
                      uint16_t *canvas, const air_op_dma_io_t *io);
bool air_op_dma_advance(air_op_dma_t *d, uint16_t target_frame);
bool air_op_dma_end(air_op_dma_t *d, uint32_t timeout_ms);
bool air_op_dma_active(const air_op_dma_t *d);
bool air_op_dma_fault(const air_op_dma_t *d);
uint16_t air_op_dma_submitted(const air_op_dma_t *d);
uint16_t air_op_dma_prepared(const air_op_dma_t *d);
uint32_t air_op_dma_strips_submitted(const air_op_dma_t *d);
uint32_t air_op_dma_frames_submitted(const air_op_dma_t *d);
uint32_t air_op_dma_decode_failures(const air_op_dma_t *d);
const uint16_t *air_op_dma_strip(const air_op_dma_t *d, int index);
