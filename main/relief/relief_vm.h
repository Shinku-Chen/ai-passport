// Exact bounded graph semantics from the four Watch ports, independent of IDF.
#pragma once
#include "relief_pack.h"

#define RELIEF_HISTORY_MAX 24u
#define RELIEF_SAVE_CAPACITY 1120u

typedef enum { RELIEF_VM_ERROR = 0, RELIEF_VM_TEXT, RELIEF_VM_OP,
               RELIEF_VM_CHOICE, RELIEF_VM_END } relief_vm_kind_t;
typedef struct {
    uint16_t node;
    uint32_t index;
    bool preview;            // source progression == "chapter" (no completion writes)
    bool adult_mode;         // source session.adultMode, restored by settings
    int32_t flag[RELIEF_KEY_MAX], progress[RELIEF_KEY_MAX];
    uint8_t flag_set[RELIEF_KEY_MAX/8], progress_set[RELIEF_KEY_MAX/8];
} relief_state_t;
typedef struct {
    relief_vm_kind_t kind;
    uint16_t node;
    uint32_t index, frame;
    uint8_t choice_count;
    uint32_t choices[RELIEF_CHOICE_MAX]; // visible edge indices, source order
    bool scope_end;          // next source node is outside this development pack
    const char *error;
} relief_view_t;
typedef struct {
    relief_pack_t *pack;
    relief_state_t state;
    // Stable checkpoints; never hold pointers into the decompressed text cache.
    relief_state_t history[RELIEF_HISTORY_MAX];
    uint8_t history_count;
    relief_view_t view;
} relief_vm_t;

bool relief_vm_init(relief_vm_t *vm, relief_pack_t *pack);
// node=NONE means graph.start. New game clears flags, retains progress.
bool relief_vm_start(relief_vm_t *vm, uint16_t node, bool preview, bool adult_mode);
const relief_view_t *relief_vm_locate(relief_vm_t *vm);
const relief_view_t *relief_vm_advance(relief_vm_t *vm);
const relief_view_t *relief_vm_choose(relief_vm_t *vm, uint32_t visible_index);
const relief_view_t *relief_vm_previous(relief_vm_t *vm);
const relief_view_t *relief_vm_skip_chapter(relief_vm_t *vm);
bool relief_vm_current_frame(const relief_vm_t *vm, relief_frame_t *out);
int32_t relief_vm_condition_value(const relief_vm_t *vm, uint16_t key);
bool relief_vm_matches(const relief_vm_t *vm, uint32_t first, uint32_t count);
// Version/episode/pack identity + all run flags and progress + CRC32 + page.
size_t relief_vm_save_encode(const relief_vm_t *vm, uint16_t page, uint8_t *out, size_t cap);
bool relief_vm_save_decode(relief_vm_t *vm, const uint8_t *data, size_t size, uint16_t *page);
bool relief_vm_save_peek(const relief_pack_t *pack, const uint8_t *data, size_t size,
                       uint16_t *node, uint32_t *index, uint16_t *page, bool *preview);
// Permanent progress is a separate record; manual/auto state never rolls it back.
size_t relief_vm_progress_encode(const relief_vm_t *vm, uint8_t *out, size_t cap);
bool relief_vm_progress_decode(relief_vm_t *vm, const uint8_t *data, size_t size);
