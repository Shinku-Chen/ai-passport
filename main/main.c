// main/main.c —— AI Passport 应用入口：BSP/LVGL 初始化后交给 yahbs_app。
//
// 按键回调保留平台既有的唤醒键守卫顺序：先消费 key_guard，再检查输入是否就绪。
// 本应用暂不进入 deep sleep，守卫不武装；该顺序与共享的唤醒测试契约一致。
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "key_guard.h"
#include "nvs_flash.h"
#include "yahbs_app.h"

static const char *TAG = "main";
static key_guard_t s_key_guard;
static volatile bool s_input_ready;

static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    (void)user;
    (void)key_guard_consume(&s_key_guard, ev == BSP_BTN_RELEASE, esp_timer_get_time());
    if (!s_input_ready) return;
    yahbs_app_key(btn, ev);
}

bsp_btn_cb_t yahbs_platform_key_cb(void) { return on_key; }
void yahbs_platform_set_ready(void) { s_input_ready = true; }

void app_main(void)
{
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        e = nvs_flash_init();
    }
    ESP_ERROR_CHECK(e);

    ESP_ERROR_CHECK(bsp_i2c_init());
    ESP_ERROR_CHECK(bsp_display_init());
    if (!bsp_lvgl_init()) {
        ESP_LOGE(TAG, "LVGL init failed");
        return;
    }
    if (bsp_lvgl_set_landscape(true) != ESP_OK) {
        ESP_LOGE(TAG, "LVGL landscape switch failed");
        return;
    }
    yahbs_app_run();
}
