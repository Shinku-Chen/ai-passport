// main/gal/gal_ima.h —— IMA ADPCM 解码（音频候选编码之一，见移植文档）。
#pragma once

#include <stddef.h>
#include <stdint.h>

// 解一块 IMA：in/len 为整块（4 字节头 + 数据），out_cap 为最多样本数。
// state 可为 NULL；非 NULL 时回填 [last_sample, step_index] 供下一块衔接。
void gal_ima_block(const uint8_t *in, size_t len, int16_t *out, size_t out_cap, int *state);
