// main/main.c —— 《青鸟 / AOI TORI》AI Passport 横屏离线阅读器。
//
// 按键语义（与已验收移植一致）：
//   标题/列表  UP/DOWN 移动，OK 进入，长 OK 返回
//   正文       短按 OK/UP/DOWN = 完成当前页或翻页/句；长 OK = 菜单
//              长 UP = 快进（松手停，当次立即下一句）；长 DOWN = 自动阅读
//   鉴赏/OP    OP 只渲染 320x180 视频，文字在下方；跳过/自然结束回同一行
//
// 线程：按键回调只入队；输入任务先拿 LVGL 锁再出队，锁失败事件留在队列。
// LVGL 对象只在输入任务持锁时改写；音频 worker 不碰 LVGL。
#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "aoitori_app.h"
#include "aoitori_audio.h"
#include "aoitori_input.h"
#include "aoitori_pack.h"
#include "aoitori_store.h"
#include "key_guard.h"
#include "power_idle.h"

#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

static const char *TAG = "main";

#define DIM_MS 60000u
#define SCREEN_OFF_MS 300000u
#define SLEEP_MS 1800000u
#define BACKLIGHT_FULL 100
#define BACKLIGHT_DIM 35
#define INPUT_TICK_MS 50
#define INPUT_STACK 8192

static aoi_pack_t s_pack;
static aoi_input_queue_t s_input;
static uint32_t s_drops_seen;
static TaskHandle_t s_input_task;
static volatile bool s_input_ready;
static uint8_t s_backlight = BACKLIGHT_FULL;
static key_guard_t s_key_guard;
static uint32_t s_last_key_ms;
static void power_tick(uint32_t now);

static void set_backlight(uint8_t percent)
{
    if (s_backlight == percent) return;
    s_backlight = percent;
    bsp_display_backlight(percent);
}

static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    (void)user;
    const bool was_armed = s_key_guard.armed;
    if (key_guard_consume(&s_key_guard, ev == BSP_BTN_RELEASE, esp_timer_get_time())) {
        if (was_armed && !s_key_guard.armed) ESP_LOGI(TAG, "wake key released");
        return;
    }
    if (!s_input_ready) return;
    const aoi_key_t key = {
        .btn = (uint8_t)btn, .ev = (uint8_t)ev,
        .ms = (uint32_t)(esp_timer_get_time() / 1000),
    };
    (void)aoi_input_push(&s_input, &key);
}

static bool app_lock(void *ctx)
{
    (void)ctx;
    return bsp_lvgl_lock(50);
}
static void app_unlock(void *ctx)
{
    (void)ctx;
    bsp_lvgl_unlock();
}
static void app_key(void *ctx, const aoi_key_t *key)
{
    (void)ctx;
    s_last_key_ms = (uint32_t)(esp_timer_get_time() / 1000);
    aoi_app_key(key);
}
static void app_tick(void *ctx, uint32_t elapsed)
{
    (void)ctx;
    aoi_app_tick(elapsed);
}
static void app_force_stop(void *ctx)
{
    (void)ctx;
    // Dropped events may have removed a RELEASE; clear held-state latches.
    aoi_app_force_stop();
}

static void input_task(void *arg)
{
    (void)arg;
    const aoi_input_sink_t sink = {
        .lock = app_lock, .unlock = app_unlock, .key = app_key,
        .tick = app_tick, .force_stop = app_force_stop,
    };
    uint32_t last = (uint32_t)(esp_timer_get_time() / 1000);
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(INPUT_TICK_MS));
        const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        const uint32_t elapsed = now - last;
        last = now;
        (void)aoi_input_pump(&s_input, &sink, NULL, elapsed, &s_drops_seen);
        // Pump may have stamped a key at a later time than the pre-pump
        // now; re-read the clock before the idle/power decision.
        const uint32_t after = (uint32_t)(esp_timer_get_time() / 1000);
        // Power policy belongs to this same app owner, after the GUI unlock.
        // app_main can return and release its 8 KiB startup stack.
        power_tick(after);
    }
}

static void enter_sleep(void)
{
    ESP_LOGI(TAG, "idle, deep sleep");
    const esp_err_t wake = esp_deep_sleep_enable_gpio_wakeup(
        1ULL << BSP_BTN_GPIO, ESP_GPIO_WAKEUP_GPIO_LOW);
    if (wake != ESP_OK) {
        ESP_LOGE(TAG, "wake source failed: %s", esp_err_to_name(wake));
        return;
    }
    set_backlight(BACKLIGHT_FULL);
    vTaskDelay(pdMS_TO_TICKS(300));
    bool flushed = false;
    if (bsp_lvgl_lock(1000)) {
        flushed = aoi_app_flush();
        bsp_lvgl_unlock();
    }
    if (!flushed) {
        ESP_LOGE(TAG, "progress flush failed; keep hardware awake");
        return;
    }
    if (!aoi_audio_stop()) {
        ESP_LOGE(TAG, "audio stop timed out; keep hardware awake");
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(200));
    (void)bsp_battery_sleep();
    (void)bsp_audio_sleep();
    (void)bsp_audio_prepare_deep_sleep();
    int level = 0;
    if (bsp_button_prepare_deep_sleep(&level) != ESP_OK) {
        ESP_LOGE(TAG, "button prepare failed");
        esp_restart();
    }
    (void)bsp_i2c_prepare_deep_sleep();
    if (level == 0) {
        ESP_LOGW(TAG, "wake pin low, restart");
        esp_restart();
    }
    if (!bsp_lvgl_lock(-1)) {
        ESP_LOGE(TAG, "no LVGL lock, restart");
        esp_restart();
    }
    (void)bsp_display_prepare_deep_sleep();
    bsp_lvgl_unlock();
    esp_deep_sleep_start();
}

static void power_tick(uint32_t now)
{
    static uint32_t last_log;
    const bool busy = aoi_app_busy();
    // A key event can stamp s_last_key_ms after this tick captured now;
    // treat a future stamp as zero idle instead of wrapping to ~49 days.
    const uint32_t idle = busy ? 0 : aoi_idle_since(now, s_last_key_ms);
    if (idle < DIM_MS && s_backlight != BACKLIGHT_FULL) set_backlight(BACKLIGHT_FULL);
    if (idle >= DIM_MS && s_backlight == BACKLIGHT_FULL) set_backlight(BACKLIGHT_DIM);
    if (idle >= SCREEN_OFF_MS && s_backlight != 0) set_backlight(0);
    if (idle >= SLEEP_MS && aoi_app_idle_ms() > 0) enter_sleep();
    if (!last_log || now - last_log > 30000) {
        last_log = now;
        ESP_LOGI(TAG, "heap=%u min=%u input_stack=%u", (unsigned)esp_get_free_heap_size(),
                 (unsigned)esp_get_minimum_free_heap_size(),
                 (unsigned)uxTaskGetStackHighWaterMark(NULL));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "AOI TORI reader boot");
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO) {
        key_guard_arm(&s_key_guard, esp_timer_get_time(), 5000000);
    }
    if (!aoi_store_init()) {
        ESP_LOGE(TAG, "NVS init failed");
    }
    (void)bsp_i2c_init();
    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE(TAG, "display/LVGL init failed");
        return;
    }
    if (!bsp_lvgl_lock(-1)) {
        ESP_LOGE(TAG, "LVGL lock failed");
        return;
    }
    (void)bsp_lvgl_set_landscape(true);
    bsp_lvgl_unlock();
    bsp_display_backlight(BACKLIGHT_FULL);

    char pack_err[96] = {0};
    const bool pack_ok = aoi_pack_mount(&s_pack, pack_err, sizeof(pack_err));
    if (!pack_ok) {
        ESP_LOGE(TAG, "pack: %s", pack_err);
    }
    // Requests can be queued while the worker initializes the codec, so the
    // first title play must happen after the worker handle exists.
    if (pack_ok && !aoi_audio_init(&s_pack)) {
        ESP_LOGE(TAG, "audio init failed");
    }
    if (!bsp_lvgl_lock(-1)) return;
    const bool app_ok = aoi_app_init(&s_pack, pack_err);
    bsp_lvgl_unlock();
    if (!app_ok) {
        ESP_LOGE(TAG, "app init failed");
        (void)aoi_audio_shutdown();
        return;
    }

    aoi_input_init(&s_input);
    if (bsp_button_init(on_key, NULL) != ESP_OK) {
        ESP_LOGE(TAG, "button init failed");
    }
    key_guard_sync_released(&s_key_guard,
                            bsp_button_read_mv() >= BSP_BTN_MV_RELEASED_MIN);
    s_input_ready = true;
    s_last_key_ms = (uint32_t)(esp_timer_get_time() / 1000);
    if (xTaskCreate(input_task, "aoi_input", INPUT_STACK, NULL, 5, &s_input_task) != pdPASS) {
        ESP_LOGE(TAG, "input task create failed");
        return;
    }

    // Return normally: ESP-IDF deletes the startup task and returns its stack
    // to the heap. All application/power work now runs in aoi_input.
}
