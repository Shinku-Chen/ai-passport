#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "key_guard.h"
#include "ginka_app.h"
#include "ginka_store_nvs.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "nvs_flash.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "ginka_main";
static QueueHandle_t s_input_queue;
static bool s_input_ready;
static key_guard_t s_key_guard;
#define KEY_GUARD_MAX_US (10LL * 1000 * 1000)

extern const uint8_t ginka_dev_pack_start[] asm("_binary_ginka_dev_r1_pack_start");
extern const uint8_t ginka_dev_pack_end[] asm("_binary_ginka_dev_r1_pack_end");

static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    (void)user;
    if (key_guard_consume(&s_key_guard, ev == BSP_BTN_RELEASE, esp_timer_get_time())) return;
    if (!s_input_ready || !s_input_queue) return;
    ginka_key_event_t event;
    event.key = (uint8_t)btn;
    switch (ev) {
    case BSP_BTN_PRESS: event.ev = GINKA_EV_PRESS; break;
    case BSP_BTN_CLICK: event.ev = GINKA_EV_CLICK; break;
    case BSP_BTN_LONG: event.ev = GINKA_EV_LONG; break;
    case BSP_BTN_RELEASE: event.ev = GINKA_EV_RELEASE; break;
    default: return;
    }
    if (btn == BSP_BTN_UP && (ev == BSP_BTN_LONG || ev == BSP_BTN_RELEASE)) {
        ginka_app_set_fast_forward_held(ev == BSP_BTN_LONG);
    }
    (void)xQueueSend(s_input_queue, &event, 0);
}

static void ginka_task(void *arg)
{
    (void)arg;
    ginka_app_run(s_input_queue);
    vTaskDelete(NULL);
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs init failed: %s", esp_err_to_name(err));
        return;
    }

    const uint32_t wake_causes = esp_sleep_get_wakeup_causes();
    if (wake_causes & (1u << ESP_SLEEP_WAKEUP_GPIO)) {
        key_guard_arm(&s_key_guard, esp_timer_get_time(), KEY_GUARD_MAX_US);
    }
    bsp_i2c_init();
    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init_landscape()) {
        ESP_LOGE(TAG, "display/LVGL init failed");
        return;
    }
    bsp_display_backlight(100);
    if (bsp_battery_init() != ESP_OK) ESP_LOGW(TAG, "battery unavailable");

    // The GINKA task still uses the store after app_main returns.
    static ginka_nvs_ctx_t nvs_ctx;
    ginka_store_t store;
    if (!ginka_nvs_store_init(&store, &nvs_ctx)) {
        ESP_LOGE(TAG, "ginka store init failed");
        return;
    }

    s_input_queue = xQueueCreate(8, sizeof(ginka_key_event_t));
    if (!s_input_queue) {
        ESP_LOGE(TAG, "input queue failed");
        return;
    }
    if (bsp_button_init(on_key, NULL) != ESP_OK) {
        ESP_LOGE(TAG, "button init failed");
        return;
    }

    s_input_ready = true;

    size_t pack_size = (size_t)(ginka_dev_pack_end - ginka_dev_pack_start);
    ESP_LOGI(TAG, "pack base=%p size=%u free=%u", ginka_dev_pack_start, (unsigned)pack_size,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    bool ok = ginka_app_init(ginka_dev_pack_start, pack_size, &store);
    if (!ok) ESP_LOGE(TAG, "content pack rejected; error screen shown");

    if (xTaskCreate(ginka_task, "ginka_app", 8192, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "app task failed");
    }
}
