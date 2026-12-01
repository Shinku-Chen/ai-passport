#pragma once

#include "ginka_pack.h"
#include "ginka_save.h"
#include "ginka_story.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

typedef enum {
    GINKA_KEY_UP = 0,
    GINKA_KEY_DOWN = 1,
    GINKA_KEY_OK = 2,
} ginka_key_t;

typedef enum {
    GINKA_EV_PRESS = 0,
    GINKA_EV_CLICK,
    GINKA_EV_LONG,
    GINKA_EV_RELEASE,
} ginka_key_ev_t;

typedef struct {
    uint8_t key;
    uint8_t ev;
} ginka_key_event_t;

bool ginka_app_init(const uint8_t *pack_data, size_t pack_size, ginka_store_t *store);
void ginka_app_run(QueueHandle_t queue);
// Input producers publish long-UP and release before attempting to enqueue.
void ginka_app_set_fast_forward_held(bool held);

#ifdef GINKA_HOST
void ginka_app_test_key(int key, bool long_press);
void ginka_app_test_key_ev(int key, int ev);
void ginka_app_test_tick(void);
void ginka_app_test_start_chapter(uint64_t node_hash);
void ginka_app_test_open_gallery(void);
void ginka_app_test_show_slots(int role);
void ginka_app_test_show_settings(void);
void ginka_app_test_show_routes(void);
void ginka_app_test_show_chapters(int route);
void ginka_app_test_show_menu(void);
void ginka_app_test_save_slot(int slot);
uint32_t ginka_app_test_node(void);
uint32_t ginka_app_test_frame(void);
uint32_t ginka_app_test_progress(void);
void ginka_app_test_set_progress(uint32_t progress);
void ginka_app_test_show_history(void);
void ginka_app_test_show_slots_page(int page);
void ginka_app_test_open_gallery_page(int page);
void ginka_app_test_show_cg(int group, int variant);
#endif
