// main/gal/gal_music.h —— 音乐播放（libopus 解码 + I2S）。
//
// 与上游 index.ux 的音乐生命周期一致：标题曲只在封面与其直接二级界面播放；
// 正文与阅读菜单静音；OP 播放期间放 OP 曲。解码在独立任务里做，按键回调不阻塞。
#pragma once

#include "gal_pack.h"

#include <stdbool.h>

enum { GAL_MUSIC_NONE = -1, GAL_MUSIC_TITLE = 0, GAL_MUSIC_OPENING = 1 };

bool gal_music_init(gal_pack_t *pk);
void gal_music_play(int track);
bool gal_music_stop(void);
int gal_music_track(void);
// 只有首个有效 PCM 写成功后才是 PLAYING；STARTING/ACTIVE 仅为已受理/已建解码器。
bool gal_music_playing(void);
// Requested track includes the bounded STARTING interval; NONE after natural end/stop.
int gal_music_requested_track(void);
bool gal_music_fault(void);
void *gal_music_task_handle(void);
bool gal_music_decoder_live(void);
extern void (*gal_music_alloc_hook)(void);
uint32_t gal_music_destroy_count(void);
uint32_t gal_music_create_count(void);
extern void (*gal_music_prestart_hook)(void);
// 测试钩子：decode_hook 在 opus_decode 返回后、帧准入前；sink_hook 在准入后、首写前。
extern void (*gal_music_decode_hook)(void);
extern void (*gal_music_sink_hook)(void);
extern uint32_t gal_music_test_sample_limit;
#ifdef GAL_MUSIC_TEST_COMMANDS
extern uint32_t gal_music_test_play_count;
extern uint32_t gal_music_test_stop_count;
extern int gal_music_test_last_play;
#endif
// 解码统计：累计样本、包数、最近一次解码耗时（us），供真机后测核对。
void gal_music_stats(uint32_t *samples, uint32_t *packets, uint32_t *last_us);
