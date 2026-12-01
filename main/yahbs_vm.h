// main/yahbs_vm.h —— WebGAL 子集的有界 VM：标签/条件跳转/选项/场景/舞台/音频。
#pragma once

#include "yahbs_save.h"
#include "yahbs_stage.h"
#include "yahbs_text.h"
#include <stdbool.h>
#include <stdint.h>

#define YAHBS_HISTORY 64
#define YAHBS_INTRO_MAX_LINES 8

typedef enum {
    YAHBS_VM_NONE = 0,
    YAHBS_VM_ADVANCE,
    YAHBS_VM_TWEEN,
    YAHBS_VM_INTRO,
    YAHBS_VM_CHOICE,
    YAHBS_VM_END,
    YAHBS_VM_AUDIO_WAIT,
    YAHBS_VM_GATE,
} yahbs_vm_phase_t;

typedef struct {
    uint16_t scene;   // display order, not the pack scene id
    uint16_t pc;
} yahbs_hist_t;

typedef struct {
    yahbs_vm_phase_t phase;
    uint8_t scene;
    uint32_t pc;
    char vars[2][YAHBS_VAR_BYTES];
    char speaker[24];
    char text[YAHBS_TEXT_MAX];
    uint32_t text_len;
    yahbs_paginated_t pages;
    uint16_t page;
    yahbs_stage_t stage;
    int32_t bgm;
    uint8_t font_px;
    uint8_t master;
    yahbs_metrics_t metrics;
    int text_w;
    int text_h;
    uint16_t stage_fade_ms;
    bool fast_forward;   // transient; skip audio/tween waits while holding FF

    bool audio_pending;
    uint32_t audio_token;
    uint32_t audio_deadline_ms;
    int32_t audio_asset;
    uint8_t audio_ch;
    bool audio_stop;

    uint32_t choice_first;
    uint8_t choice_count;
    uint8_t choice_sel;

    char intro[YAHBS_TEXT_MAX];
    uint8_t intro_lines;
    uint8_t intro_shown;
    bool intro_user;
    bool intro_user_revealed;
    bool intro_hold;
    uint8_t intro_font;
    uint32_t intro_start_ms;
    uint32_t intro_line_at[YAHBS_INTRO_MAX_LINES];
    uint32_t intro_delay[YAHBS_INTRO_MAX_LINES];
    uint32_t intro_b_ms;
    uint32_t intro_block_until_ms;
    uint32_t intro_next_ms;
    uint32_t intro_until_ms;

    bool gate_fatal;
    bool gate_to_choice;
    char gate[192];

    uint16_t unlock[YAHBS_CG_BYTES];
    yahbs_hist_t hist[YAHBS_HISTORY];
    uint8_t hist_count;
    uint8_t hist_head;
    uint16_t line;
} yahbs_vm_t;

void yahbs_vm_init(yahbs_vm_t *vm, const yahbs_metrics_t *metrics,
                   uint8_t font_px, uint8_t master, int text_w, int text_h);
bool yahbs_vm_begin(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen);
bool yahbs_vm_resume(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen);
bool yahbs_vm_advance(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen);
bool yahbs_vm_fast_advance(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen);
bool yahbs_vm_choose(yahbs_vm_t *vm, int idx, uint32_t now_ms, char *err, size_t errlen);
bool yahbs_vm_intro_ok(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen);
uint8_t yahbs_vm_intro_line_alpha(const yahbs_vm_t *vm, uint8_t line,
                                  uint32_t now_ms);
bool yahbs_vm_intro_blocking(const yahbs_vm_t *vm, uint32_t now_ms);
bool yahbs_vm_tick(yahbs_vm_t *vm, uint32_t now_ms, char *err, size_t errlen);
void yahbs_vm_gate_ok(yahbs_vm_t *vm, bool *to_title, uint32_t now_ms,
                      char *err, size_t errlen);
bool yahbs_vm_set_font(yahbs_vm_t *vm, const yahbs_metrics_t *metrics,
                       uint8_t px, char *err, size_t errlen);

bool yahbs_vm_fill_save(const yahbs_vm_t *vm, yahbs_save_t *st);
bool yahbs_vm_load(yahbs_vm_t *vm, const yahbs_save_t *st,
                   const yahbs_metrics_t *metrics, uint32_t now_ms,
                   char *err, size_t errlen);
const char *yahbs_vm_scene_name(const yahbs_vm_t *vm);
bool yahbs_vm_is_good_end(const yahbs_vm_t *vm);
