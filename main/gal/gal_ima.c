// main/gal/gal_ima.c —— IMA ADPCM 解码（4 bit/样本，1016 样本/块 + 4 字节头）。
//
// 只做解码：把一块 505 字节（4 字节头 + 501 字节数据）还原成 1016 个 int16。
// 无动态分配、无大栈帧，供音频任务按块推进。本文件同时用于测量解码器的
// 真实 flash/RAM 成本（见 docs/development/engineering/mahoyo-port.md）。
#include "gal_ima.h"

#include <string.h>

static const int16_t ima_index[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8,
};

static const int16_t ima_step[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
    253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
    11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767,
};

void gal_ima_block(const uint8_t *in, size_t len, int16_t *out, size_t out_cap,
                   int *state)
{
    if (!in || len < 4 || !out || out_cap == 0) {
        return;
    }
    int32_t sample = (int16_t)(in[0] | (in[1] << 8));
    int index = in[2];
    if (index > 88) index = 88;
    size_t produced = 0;
    if (produced < out_cap) {
        out[produced++] = (int16_t)sample;
    }
    for (size_t i = 4; i < len && produced < out_cap; i++) {
        const uint8_t byte = in[i];
        for (int half = 0; half < 2 && produced < out_cap; half++) {
            const int code = half ? (byte >> 4) : (byte & 0x0F);
            const int32_t step = ima_step[index];
            int32_t diff = step >> 3;
            if (code & 1) diff += step >> 2;
            if (code & 2) diff += step >> 1;
            if (code & 4) diff += step;
            if (code & 8) {
                sample -= diff;
            } else {
                sample += diff;
            }
            if (sample > 32767) sample = 32767;
            if (sample < -32768) sample = -32768;
            index += ima_index[code];
            if (index < 0) index = 0;
            if (index > 88) index = 88;
            out[produced++] = (int16_t)sample;
        }
    }
    if (state) {
        state[0] = sample;
        state[1] = index;
    }
}
