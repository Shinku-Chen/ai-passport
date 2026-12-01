// Bounded Ogg Opus demuxer. No whole-stream copy and no libogg dependency.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NINE_OGG_MAX_PACKET 2048u
#define NINE_OGG_MAX_FRAME 5760u

typedef struct {
    uint32_t channels, pre_skip, input_rate, gain_q8, mapping;
    uint32_t serial, last_granule, pages, packets;
    uint32_t max_packet, max_frame_samples, packet_samples;
    bool eos;
} nine_ogg_info_t;

bool nine_ogg_scan(const uint8_t *data, size_t size, nine_ogg_info_t *out,
                   const char **error);

typedef struct {
    const uint8_t *data;
    size_t size;
    uint32_t pos, serial, next_seq, pre_skip, max_frame, channels, input_rate, gain_q8, mapping;
    uint8_t packet[NINE_OGG_MAX_PACKET];
    size_t packet_len;
    uint32_t page_start, page_body, page_end, last_granule;
    uint8_t page_seg[255];
    uint8_t page_nseg, page_seg_index;
    uint16_t page_body_offset;
    bool page_active, packet_open, eos, done;
    const char *error;
} nine_ogg_reader_t;

bool nine_ogg_reader_init(nine_ogg_reader_t *r, const uint8_t *data, size_t size,
                          uint32_t serial, uint32_t pre_skip, uint32_t max_frame,
                          const char **error);
// 0 = packet, 1 = clean end, -1 = error.
int nine_ogg_next_packet(nine_ogg_reader_t *r, const uint8_t **packet,
                         size_t *length, const char **error);
