#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint16_t (*ginka_text_width_fn)(void *ctx, uint32_t codepoint);

typedef struct {
    uint32_t start;
    uint32_t end;
    uint8_t lines;
} ginka_text_page_t;

int ginka_text_paginate(const char *text, ginka_text_width_fn width, void *ctx,
                        uint16_t max_width, uint8_t max_lines,
                        ginka_text_page_t *pages, int max_pages);
int ginka_text_render_page(const char *text, const ginka_text_page_t *page,
                           ginka_text_width_fn width, void *ctx,
                           uint16_t max_width, char *out, size_t out_size);
uint16_t ginka_text_default_width(void *ctx, uint32_t codepoint);
int ginka_text_utf8_decode(const char *text, uint32_t *codepoint);
int ginka_text_utf8_encode(uint32_t codepoint, char *out);
bool ginka_text_is_closing(uint32_t codepoint);
