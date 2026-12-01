// main/yahbs_font.c —— LVGL 9 的 adv_w 已经是像素，不能再除 16。
#include "yahbs_font.h"

static int lv_advance(void *ctx, uint32_t cp)
{
    const lv_font_t *font = (const lv_font_t *)ctx;
    lv_font_glyph_dsc_t dsc;
    if (!lv_font_get_glyph_dsc(font, &dsc, cp, 0)) return 0;
    return dsc.adv_w > 0 ? (int)dsc.adv_w : 0;
}

const lv_font_t *yahbs_font(uint8_t px)
{
    if (px == 13) return &yahbs_cjk_13;
    return px == 20 ? &yahbs_cjk_20 : &yahbs_cjk_16;
}

void yahbs_font_metrics(uint8_t px, yahbs_metrics_t *m)
{
    const lv_font_t *font = yahbs_font(px);
    m->line_height = font->line_height;
    m->advance = lv_advance;
    m->ctx = (void *)font;
}
