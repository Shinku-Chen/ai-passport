// Re:LieF RW5 pack v3 (pinned upstream 503c43c). All integers are unsigned little-endian unless noted.
// Offsets are absolute file offsets. String references are byte offsets in the
// script string pool, UTF-8 NUL terminated. No file contains native pointers.
#pragma once
#include <stdint.h>
#define RELIEF_FORMAT_VERSION 3u
#define RELIEF_SCRIPT_MAGIC "RELSC3\0\0"
#define RELIEF_IMAGE_MAGIC "RELIM3\0\0"
#define RELIEF_NONE UINT32_C(0xffffffff)
#define RELIEF_SCOPE_END UINT16_C(0xfffe)
#define RELIEF_MAX_VARS 128u
#define RELIEF_TEXT_BLOCK_MAX 8192u
#define RELIEF_ART_WIDTH 320u
#define RELIEF_ART_HEIGHT 180u
#define RELIEF_IMAGE_BLOCK_ROWS 8u
#define RELIEF_VAR_PERSISTENT 1u
#define RELIEF_FRAME_TEXT 0u
#define RELIEF_FRAME_OP 1u
#define RELIEF_COND_TRUE 0u
#define RELIEF_COND_EQ 1u
#define RELIEF_COND_NE 2u
#define RELIEF_COND_LT 3u
#define RELIEF_COND_LE 4u
#define RELIEF_COND_GT 5u
#define RELIEF_COND_GE 6u
// RPN: AND consumes the previous value operands (value is operand count).
// NOT consumes one value operand. Used only for source when[1] inversion.
#define RELIEF_COND_AND 7u
#define RELIEF_COND_NOT 8u
#define RELIEF_EFFECT_SET 0u
#define RELIEF_EFFECT_ADD 1u
#define RELIEF_IMG_JPEG 0u
#define RELIEF_IMG_INDEXED 1u
// Audio record kind: 1 = development IMA ADPCM, 2 = source Ogg Opus
// bytes decoded on device. Kind 0 is unused.
#define RELIEF_AUDIO_IMA_ADPCM 1u
#define RELIEF_AUDIO_SOURCE_OPUS 2u
// Mono IMA blocks: 256 samples/block. Each 132-byte block starts with LE
// int16 predictor (sample 0), uint8 step-index, uint8 zero, then 128 bytes
// of sample 1..255 nibbles (low nibble first; last high nibble padding).
// Final block pads repeated last sample. True playback duration uses duration_ms.
// CRC32 is over the entire file with this crc32 member's four bytes zeroed.
typedef struct {
 uint8_t magic[8];
 uint32_t version, file_size, crc32;
 uint32_t episode_str, title_str, source_sha_str, start_node;
 uint32_t node_count, nodes_offset;
 uint32_t frame_count, frames_offset;
 uint32_t block_count, blocks_offset;
 uint32_t visual_count, visuals_offset;
 uint32_t layer_count, layers_offset;
 uint32_t var_count, vars_offset;
 uint32_t condition_count, conditions_offset;
 uint32_t effect_count, effects_offset;
 uint32_t edge_count, edges_offset;
 uint32_t chapter_count, chapters_offset;
 uint32_t ending_count, endings_offset;
 uint32_t gallery_count, gallery_offset;
 uint32_t strings_offset, strings_size;
 // v3: reserved[0] = trueClear key, reserved[1] = adultMode key,
 // reserved[2] = pack id (1), reserved[3] = gallery group count,
 // reserved[4] = hinako key, reserved[5] = ruka key, reserved[6] = momo key.
 uint32_t reserved[29];
} relief_script_header_t; // 256 bytes
typedef struct {
 uint32_t first_frame, frame_count;
 uint32_t first_effect, effect_count;
 uint32_t first_next, next_count;
 uint32_t first_choice, choice_count;
 uint32_t title_str, chapter, id_str, source_str;
} relief_node_record_t; // 48 bytes, completion is appended to node effects.
typedef struct {
 uint32_t kind, visual, text_block, text_offset, text_length, speaker_str;
} relief_frame_record_t; // 24 bytes. OP has no text; visual may be NONE.
typedef struct {
 uint32_t data_offset, compressed_size, raw_size, crc32;
} relief_text_block_record_t; // 16 bytes; zlib stream; raw_size <=8192.
typedef struct { uint32_t first_layer, layer_count; } relief_visual_record_t;
typedef struct {
 uint32_t image;
 int32_t x, y;
 uint32_t width, height, opacity;
} relief_layer_record_t; // 24 bytes; opacity 0..255; image is already cropped.
typedef struct { uint32_t name_str, flags; } relief_var_record_t;
typedef struct { uint32_t op, variable; int32_t value; } relief_condition_record_t;
typedef struct { uint32_t op, variable; int32_t value; } relief_effect_record_t;
typedef struct {
 uint32_t target, first_condition, condition_count;
 uint32_t first_effect, effect_count, label_str;
} relief_edge_record_t; // 24 bytes, target NONE = end; nexts preserve source order.
// Choices use the pinned engine.js semantics: filter by condition and keep
// source order; an empty visible set is a data error (no synthetic fallback).
// Node completion effects execute at the frame boundary before the choice.
typedef struct { uint32_t title_str, preview_str, node; } relief_chapter_record_t;
typedef struct { uint32_t name_str, variable, description_str; } relief_ending_record_t;
typedef struct { uint32_t name_str, image, group; } relief_gallery_record_t;
typedef struct {
 uint8_t magic[8];
 uint32_t version, file_size, crc32;
 uint32_t image_count, images_offset;
 uint32_t op_count, op_offset;
 uint32_t audio_count, audio_offset;
 uint32_t title_images[3], title_logo;
 uint32_t reserved[17];
} relief_image_header_t; // 128 bytes
typedef struct {
 uint32_t kind, width, height, data_offset, data_size, crc32, reserved[2];
} relief_image_record_t; // 32 bytes
// INDEXED image data: palette_count, block_rows, block_count (three u32),
// then RGBA8888 palette[palette_count], then block records[block_count].
// Block offsets are absolute file offsets. Each zlib block expands to
// width*min(block_rows,remaining_rows) palette indices (one byte/pixel).
// Palette alpha is applied together with layer opacity. No full-image inflate.
typedef struct { uint32_t data_offset, compressed_size; } relief_image_block_t;
typedef struct { uint32_t image, timestamp_ms, duration_ms; } relief_op_record_t;
typedef struct {
 uint32_t kind, name_str, data_offset, data_size, duration_ms, sample_rate, channels, crc32;
} relief_audio_record_t; // 32 bytes; name_str uses SCRIPT string pool.
