#include "nvs.h"
#include "nvs_stub.h"
#include <stdio.h>
#include <string.h>
#define MAX_NS 4
#define MAX_ITEMS 64
#define MAX_BLOB 2048
typedef struct { char ns[24], key[16]; unsigned char data[MAX_BLOB]; size_t len; int used; } item_t;
static item_t items[MAX_ITEMS];
static char namespaces[MAX_NS][24];
static int ns_count;
static int ns_registered(const char *ns) {
    for (int i = 0; i < ns_count; ++i) if (strcmp(namespaces[i], ns) == 0) return 1;
    return 0;
}
bool knvs_namespace_seen(const char *ns) { return ns && ns_registered(ns); }
int knvs_item_count(void) { int n=0; for(int i=0;i<MAX_ITEMS;i++) if(items[i].used) n++; return n; }
bool knvs_has_key(const char *ns, const char *key) {
    for (int i=0;i<MAX_ITEMS;i++) if(items[i].used && strcmp(items[i].ns,ns)==0 && strcmp(items[i].key,key)==0) return true;
    return false;
}
bool knvs_corrupt_byte(const char *ns, const char *key, size_t offset) {
    for (int i=0;i<MAX_ITEMS;i++) if(items[i].used && strcmp(items[i].ns,ns)==0 && strcmp(items[i].key,key)==0) {
        if (offset >= items[i].len) return false;
        items[i].data[offset] ^= 0xA5u; return true;
    }
    return false;
}
size_t knvs_key_count_prefix(const char *ns, const char *prefix) {
    size_t n=0, plen=strlen(prefix);
    for (int i=0;i<MAX_ITEMS;i++) if(items[i].used && strcmp(items[i].ns,ns)==0 && strncmp(items[i].key,prefix,plen)==0) n++;
    return n;
}
const char *esp_err_to_name(esp_err_t err) { (void)err; return "stub"; }
esp_err_t nvs_open(const char *ns, nvs_open_mode_t mode, nvs_handle_t *out) {
    (void)mode;
    if (!ns || !out) return ESP_FAIL;
    for (int i = 0; i < ns_count; ++i) if (strcmp(namespaces[i], ns) == 0) { *out = i; return ESP_OK; }
    if (ns_count >= MAX_NS) return ESP_FAIL;
    snprintf(namespaces[ns_count], sizeof(namespaces[ns_count]), "%s", ns);
    *out = ns_count++;
    return ESP_OK;
}
static item_t *find(nvs_handle_t h, const char *key) {
    if (h < 0 || h >= ns_count || !key) return NULL;
    for (int i = 0; i < MAX_ITEMS; ++i)
        if (items[i].used && strcmp(items[i].ns, namespaces[h]) == 0 && strcmp(items[i].key, key) == 0) return &items[i];
    return NULL;
}
esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *length) {
    item_t *it = find(h, key);
    if (!it) return ESP_ERR_NVS_NOT_FOUND;
    if (!out || !length) return ESP_FAIL;
    if (*length < it->len) return ESP_ERR_NVS_INVALID_LENGTH;
    memcpy(out, it->data, it->len); *length = it->len; return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *data, size_t length) {
    if (h < 0 || h >= ns_count || !key || !data || length > MAX_BLOB) return ESP_FAIL;
    if (strlen(key) > 15) return ESP_FAIL;
    item_t *it = find(h, key);
    if (!it) for (int i = 0; i < MAX_ITEMS; ++i) if (!items[i].used) { it = &items[i]; break; }
    if (!it) return ESP_FAIL;
    memset(it, 0, sizeof(*it)); it->used = 1;
    snprintf(it->ns, sizeof(it->ns), "%s", namespaces[h]); snprintf(it->key, sizeof(it->key), "%s", key);
    memcpy(it->data, data, length); it->len = length; return ESP_OK;
}
esp_err_t nvs_erase_key(nvs_handle_t h, const char *key) {
    item_t *it = find(h, key); if (!it) return ESP_ERR_NVS_NOT_FOUND;
    memset(it, 0, sizeof(*it)); return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t h) { (void)h; return ESP_OK; }
void nvs_close(nvs_handle_t h) { (void)h; }
