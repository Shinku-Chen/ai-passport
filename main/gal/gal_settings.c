// main/gal/gal_settings.c —— 阅读设置持久化。
#include "gal_settings.h"

#include "nvs.h"

#include <string.h>

#define NS "galcfg"
#define KEY "cfg"
#define VERSION 2u

typedef struct {
    uint16_t version;
    uint8_t font_large;
    uint8_t text_speed;
    uint8_t auto_speed;
    uint8_t panel_opa;
    uint8_t sound;
    uint8_t title_theme;
} blob_t;

void gal_settings_defaults(gal_settings_t *s)
{
    memset(s, 0, sizeof(*s));
    s->font_large = 0;
    s->text_speed = 0;
    s->auto_speed = 1;
    s->panel_opa = 70;
    s->sound = 1;
    s->title_theme = 0;
}

bool gal_settings_load(gal_settings_t *s)
{
    gal_settings_defaults(s);
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    blob_t b;
    size_t len = sizeof(b);
    esp_err_t err = nvs_get_blob(h, KEY, &b, &len);
    nvs_close(h);
    if (err != ESP_OK || len != sizeof(b) || b.version != VERSION) {
        return false;
    }
    s->font_large = b.font_large ? 1 : 0;
    s->text_speed = b.text_speed ? 1 : 0;
    s->auto_speed = b.auto_speed > 2 ? 2 : b.auto_speed;
    s->panel_opa = (b.panel_opa < 45 || b.panel_opa > 90) ? 70 : b.panel_opa;
    s->sound = b.sound ? 1 : 0;
    s->title_theme = b.title_theme > 2 ? 0 : b.title_theme;
    return true;
}

bool gal_settings_save(const gal_settings_t *s)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    blob_t b = {
        .version = VERSION,
        .font_large = s->font_large,
        .text_speed = s->text_speed,
        .auto_speed = s->auto_speed,
        .panel_opa = s->panel_opa,
        .sound = s->sound,
        .title_theme = s->title_theme,
    };
    const esp_err_t err = nvs_set_blob(h, KEY, &b, sizeof(b));
    if (err == ESP_OK) {
        (void)nvs_commit(h);
    }
    nvs_close(h);
    return err == ESP_OK;
}
