#include "../main/aoitori/aoitori_app.c"
#include "bsp_audio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include <windows.h>
#include <stdatomic.h>
#include "nvs.h"
extern unsigned aoi_test_nvs_writes;
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)){fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);exit(1);} } while(0)
static uint64_t s_start_ms;
int64_t esp_timer_get_time(void) { return (int64_t)(GetTickCount64()-s_start_ms)*1000; }
typedef struct { void (*fn)(void*); void *arg; } task_start_t;
static task_start_t s_starts[16]; static int s_start_count;
static DWORD WINAPI task_entry(LPVOID p) { task_start_t *t=(task_start_t*)p; t->fn(t->arg); return 0; }
BaseType_t xTaskCreate(void (*fn)(void*), const char *name, uint32_t stack, void *arg,
                       unsigned prio, TaskHandle_t *out) {
    (void)name;(void)stack;(void)prio;
    if(s_start_count>=16) return 0;
    task_start_t *t=&s_starts[s_start_count++]; t->fn=fn; t->arg=arg;
    HANDLE h=CreateThread(NULL,0,task_entry,t,0,NULL);
    if(!h) return 0;
    if(out) *out=h;
    return pdPASS;
}
void vTaskDelay(TickType_t ticks) { Sleep((DWORD)ticks); }
void vTaskDelete(TaskHandle_t task) { (void)task; ExitThread(0); }
static atomic_uint writes, samples, fmt_ok;
static atomic_int sink_fail, block_sink, sink_entered, sink_release;
static atomic_uint flushes;
static unsigned op_unique, op_calls; static unsigned char op_seen[1024];
bool aoi_gfx_show_op_impl(const aoi_pack_t*,uint16_t,char*,size_t);
bool aoi_gfx_show_op(const aoi_pack_t *p, uint16_t f, char *e, size_t n)
{
    const bool ok = aoi_gfx_show_op_impl(p, f, e, n);
    if (ok && f < 1024) { ++op_calls; if (!op_seen[f]) ++op_unique; op_seen[f] = 1; }
    return ok;
}
esp_err_t bsp_audio_init(void) { return ESP_OK; }
esp_err_t bsp_audio_set_format(uint32_t hz, uint8_t bits, uint8_t ch) {
    CHECK(hz==48000 && bits==16 && ch==1); atomic_fetch_add(&fmt_ok,1); return ESP_OK;
}
void bsp_audio_set_volume(uint8_t percent) { (void)percent; }
esp_err_t bsp_audio_write(const void *data, size_t bytes) {
    CHECK(data && bytes);
    if (atomic_load(&block_sink)) {
        atomic_store(&sink_entered, 1);
        while (!atomic_load(&sink_release)) Sleep(1);
    }
    if (atomic_load(&sink_fail)) return ESP_FAIL;
    atomic_fetch_add(&writes,1); atomic_fetch_add(&samples,(unsigned)bytes/2); return ESP_OK;
}
static uint16_t framebuffer[320*240], draw[320*12];
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
    const unsigned stride=lv_display_get_buf_active(d)->header.stride;
    for(int y=a->y1;y<=a->y2;y++) for(int x=a->x1;x<=a->x2;x++)
        if(x>=0&&x<320&&y>=0&&y<240) framebuffer[y*320+x]=((uint16_t*)(px+(y-a->y1)*stride))[x-a->x1];
    atomic_fetch_add(&flushes, 1);
    lv_display_flush_ready(d);
}
static void render(void) { lv_obj_update_layout(s_app.ui.root); lv_refr_now(NULL); }
static void key(unsigned btn,unsigned ev) { aoi_key_t k={.btn=(uint8_t)btn,.ev=(uint8_t)ev,.ms=(uint32_t)(esp_timer_get_time()/1000)}; aoi_app_key(&k); render(); }
static bool wait_for(bool (*pred)(void), unsigned ms) {
    for(unsigned i=0;i<ms;i++){ if(pred()) return true; Sleep(1); }
    return pred();
}
static bool audio_on(void){ return aoi_audio_playing(); }
static bool owner_audio(void){ return s_app.pk && s_app.pk->scratch_owner==AOI_SCRATCH_AUDIO; }
static bool owner_free(void){ return s_app.pk && s_app.pk->scratch_owner==0; }

typedef struct {
    uint32_t frame; uint16_t node, chunk;
    page_t page; size_t page_start, page_next; bool page_done;
    uint16_t visual; bool visual_ready; uint32_t gfx_hash;
    char speaker[64], body[384], page_text[384];
    hist_t hist[24]; uint8_t hist_count, hist_head;
    uint16_t unlock; uint8_t font_size;
} snap_t;
static uint32_t gfx_hash_now(void)
{
    const uint16_t *px = aoi_gfx_pixels();
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < 320u * 180u; ++i) { h ^= px[i]; h *= 16777619u; }
    return h;
}
static void snap_now(snap_t *s)
{
    memset(s, 0, sizeof(*s));
    s->frame = s_app.frame; s->node = s_app.node; s->chunk = s_app.chunk;
    s->page = s_app.page; s->page_start = s_app.page_start;
    s->page_next = s_app.page_next; s->page_done = s_app.page_done;
    s->visual = aoi_gfx_current_visual(); s->visual_ready = s_app.visual_ready;
    s->gfx_hash = gfx_hash_now();
    memcpy(s->speaker, s_app.speaker, sizeof(s->speaker));
    memcpy(s->body, s_app.body, sizeof(s->body));
    memcpy(s->page_text, s_app.page_text, sizeof(s->page_text));
    memcpy(s->hist, s_app.hist, sizeof(s->hist));
    s->hist_count = s_app.hist_count; s->hist_head = s_app.hist_head;
    s->unlock = s_app.unlock; s->font_size = s_app.settings.font_size;
}
static bool snap_equal(const snap_t *a, const snap_t *b)
{
    return a->frame == b->frame && a->node == b->node && a->chunk == b->chunk &&
           a->page == b->page && a->page_start == b->page_start &&
           a->page_next == b->page_next && a->page_done == b->page_done &&
           a->visual == b->visual && a->visual_ready == b->visual_ready &&
           a->gfx_hash == b->gfx_hash && a->hist_count == b->hist_count &&
           a->hist_head == b->hist_head && a->unlock == b->unlock &&
           a->font_size == b->font_size &&
           !memcmp(a->speaker, b->speaker, sizeof(a->speaker)) &&
           !memcmp(a->body, b->body, sizeof(a->body)) &&
           !memcmp(a->page_text, b->page_text, sizeof(a->page_text)) &&
           !memcmp(a->hist, b->hist, sizeof(a->hist));
}
static void raw_blob(const char *key, const void *data, size_t len)
{
    nvs_handle_t h;
    CHECK(nvs_open("aoitori", NVS_READWRITE, &h) == ESP_OK);
    CHECK(nvs_set_blob(h, key, data, len) == ESP_OK);
    CHECK(nvs_commit(h) == ESP_OK);
    nvs_close(h);
}

int main(int argc,char **argv) {
    if(argc!=2) return 2;
    s_start_ms=GetTickCount64();
    FILE *f=fopen(argv[1],"rb"); CHECK(f); fseek(f,0,SEEK_END); long n=ftell(f); rewind(f);
    unsigned char *blob=malloc((size_t)n); CHECK(blob&&fread(blob,1,(size_t)n,f)==(size_t)n); fclose(f);
    aoi_pack_t pk_local; char err[128]={0};
    CHECK(aoi_pack_load(&pk_local,blob,(uint32_t)n,err,sizeof(err)));
    CHECK(aoi_store_init());
    lv_init();
    lv_display_t *d=lv_display_create(320,240); CHECK(d);
    lv_display_set_color_format(d,LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d,draw,NULL,sizeof(draw),LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,flush);
    CHECK(aoi_audio_init(&pk_local));
    CHECK(aoi_app_init(&pk_local,NULL));
    render();
    CHECK(wait_for(audio_on,3000));
    CHECK(aoi_audio_track()==AOI_AUDIO_TITLE);
    CHECK(aoi_audio_stop()); CHECK(wait_for(owner_free,1500));
    CHECK(load_frame(0,false));
    CHECK(s_app.page==PAGE_READ && s_app.body[0]);
    render();
    // Pack identity and NVS read-back transaction.
    aoi_save_t sv; memset(&sv,0,sizeof(sv));
    sv.pack_id=pk_local.pack_id; sv.pack_bytes=pk_local.total; sv.frame=s_app.frame;
    sv.node=s_app.node; sv.chunk=s_app.chunk; sv.flags=s_app.unlock;
    CHECK(aoi_store_save_slot(0,&sv));
    aoi_save_t got; CHECK(aoi_store_load_slot(0,&got));
    CHECK(got.pack_id==pk_local.pack_id && got.pack_bytes==pk_local.total && got.frame==sv.frame);
    aoi_save_t wrong=got; wrong.pack_id^=1u; CHECK(!save_matches_pack(&wrong));
    CHECK(aoi_audio_play(0,false)); CHECK(wait_for(owner_audio,1500));
    char sp[64], body[512];
    CHECK(!aoi_pack_text(&pk_local,0,sp,sizeof(sp),body,sizeof(body)));
    CHECK(aoi_audio_stop()); CHECK(wait_for(owner_free,1500));
    CHECK(aoi_pack_text(&pk_local,0,sp,sizeof(sp),body,sizeof(body)) && body[0]);

    // Save/anchor validation and transaction rollback.
    s_app.settings.font_size = 20;
    s_app.settings.text_speed = 0;
    uint32_t candidates[] = {1736, 40623};
    int long_found = 0;
    for (unsigned i = 0; i < 2; ++i) {
        CHECK(load_frame(candidates[i], false));
        if (!s_app.page_done) { long_found = 1; break; }
    }
    CHECK(long_found);
    s_app.page_start = s_app.page_next;
    CHECK(build_page());
    const size_t anchor = s_app.page_start;
    const size_t next_anchor = s_app.page_next;
    const bool next_done = s_app.page_done;
    const uint32_t saved_frame = s_app.frame;
    show_slots(true);
    s_app.slot_cursor = 0;
    activate_row();
    aoi_save_t saved;
    CHECK(aoi_store_load_slot(0, &saved));
    CHECK(saved.page_start == anchor && saved.font_size == 20);
    CHECK(load_frame_restore(&saved, NULL, 0));
    CHECK(s_app.frame == saved_frame && s_app.page_start == anchor);
    if (!next_done) {
        advance_page();
        CHECK(s_app.page_start == next_anchor);
    }
    CHECK(load_frame_restore(&saved, NULL, 0));

    snap_t live; snap_now(&live);
    unsigned nvs_before = aoi_test_nvs_writes;
    aoi_save_t bad = saved;
    bad.pack_id ^= 1u;
    CHECK(!load_frame_restore(&bad, NULL, 0));
    { snap_t after; snap_now(&after); CHECK(snap_equal(&live, &after)); }
    CHECK(aoi_test_nvs_writes == nvs_before);
    bad = saved; bad.chunk ^= 1u;
    CHECK(!load_frame_restore(&bad, NULL, 0));
    { snap_t after; snap_now(&after); CHECK(snap_equal(&live, &after)); }
    CHECK(aoi_test_nvs_writes == nvs_before);
    bad = saved; bad.font_size = 18;
    CHECK(!load_frame_restore(&bad, NULL, 0));
    { snap_t after; snap_now(&after); CHECK(snap_equal(&live, &after)); }
    CHECK(aoi_test_nvs_writes == nvs_before);
    bad = saved; bad.page_start = 385;
    CHECK(!load_frame_restore(&bad, NULL, 0));
    { snap_t after; snap_now(&after); CHECK(snap_equal(&live, &after)); }
    CHECK(aoi_test_nvs_writes == nvs_before);
    size_t bad_anchor = anchor;
    for (unsigned k = 1; k <= 2; ++k) {
        if (!anchor_valid(s_app.body, anchor + k, 20)) { bad_anchor = anchor + k; break; }
    }
    CHECK(bad_anchor != anchor);
    bad = saved; bad.page_start = (uint16_t)bad_anchor;
    CHECK(!load_frame_restore(&bad, NULL, 0));
    { snap_t after; snap_now(&after); CHECK(snap_equal(&live, &after)); }
    CHECK(aoi_test_nvs_writes == nvs_before);

    uint8_t junk[8] = {0};
    raw_blob("save2", junk, sizeof(junk));
    aoi_save_t tmp;
    CHECK(!aoi_store_load_slot(2, &tmp));
    // Old v2 record is rejected, not clamped.
    struct __attribute__((packed)) { uint32_t magic; uint16_t version, kind; uint32_t len, crc; } hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = 0x414F4954u; hdr.version = 2; hdr.kind = 4;
    hdr.len = sizeof(saved); hdr.crc = aoi_crc32((const uint8_t *)&saved, sizeof(saved));
    uint8_t old[sizeof(hdr) + sizeof(saved)];
    memcpy(old, &hdr, sizeof(hdr)); memcpy(old + sizeof(hdr), &saved, sizeof(saved));
    raw_blob("save1", old, sizeof(old));
    CHECK(!aoi_store_load_slot(1, &tmp));
    puts("SAVE_R2 invalid pack/node/chunk/font/anchor/trunc/v2: state+NVS preserved");
    { snap_t after; snap_now(&after); CHECK(snap_equal(&live, &after)); }

    // Audio START: first sink failure is visible, never _playing/samples.
    CHECK(aoi_audio_stop()); CHECK(wait_for(owner_free, 1500));
    unsigned writes_before = atomic_load(&writes);
    atomic_store(&sink_fail, 1);
    CHECK(aoi_audio_play(0, false));
    for (int i = 0; i < 2000 && !aoi_audio_fault(); ++i) Sleep(1);
    CHECK(aoi_audio_fault());
    CHECK(!aoi_audio_playing());
    CHECK(aoi_audio_samples() == 0);
    CHECK(atomic_load(&writes) == writes_before);
    CHECK(aoi_audio_stop()); CHECK(wait_for(owner_free, 1500));
    CHECK(aoi_audio_fault());
    aoi_audio_clear_fault();
    atomic_store(&sink_fail, 0);

    // Stop during the first blocked sink cannot install a late ACTIVE.
    atomic_store(&block_sink, 1); atomic_store(&sink_entered, 0); atomic_store(&sink_release, 0);
    writes_before = atomic_load(&writes);
    CHECK(aoi_audio_play(0, false));
    for (int i = 0; i < 2000 && !atomic_load(&sink_entered); ++i) Sleep(1);
    CHECK(atomic_load(&sink_entered));
    CHECK(aoi_audio_pending());
    CHECK(!aoi_audio_playing());
    CHECK(!aoi_audio_stop());
    CHECK(aoi_audio_fault());
    atomic_store(&sink_release, 1); atomic_store(&block_sink, 0);
    CHECK(wait_for(owner_free, 2500));
    CHECK(atomic_load(&writes) == writes_before + 1);
    CHECK(!aoi_audio_playing());
    CHECK(aoi_audio_samples() == 0);
    CHECK(aoi_audio_stop());
    aoi_audio_clear_fault();

    // Switch while the old first sink is blocked: old generation must not
    // install the new track; the new generation must start on its own write.
    atomic_store(&block_sink, 1); atomic_store(&sink_entered, 0); atomic_store(&sink_release, 0);
    CHECK(aoi_audio_play(0, false));
    for (int i = 0; i < 2000 && !atomic_load(&sink_entered); ++i) Sleep(1);
    CHECK(atomic_load(&sink_entered));
    CHECK(aoi_audio_play(1, false));
    atomic_store(&sink_release, 1); atomic_store(&block_sink, 0);
    for (int i = 0; i < 3000 && !(aoi_audio_playing() && aoi_audio_track() == 1); ++i) Sleep(1);
    CHECK(aoi_audio_playing() && aoi_audio_track() == 1);
    CHECK(aoi_audio_samples() > 0);
    CHECK(aoi_audio_stop()); CHECK(wait_for(owner_free, 1500));
    CHECK(aoi_audio_stop());
    CHECK(!aoi_audio_fault());
    // OP 417 frames with the real audio worker/owner and real UI.
    show_title(); CHECK(wait_for(audio_on,2000));
    s_app.list_cursor=4; show_gallery(); start_op();
    CHECK(wait_for(audio_on,3000));
    render();
    unsigned refresh_passes = 0;
    for (unsigned i=0; i < pk_local.meta->op_count; ++i) {
        s_app.op_start_us = esp_timer_get_time() - (int64_t)((i+1) * pk_local.meta->op_duration_ms * 1000LL / pk_local.meta->op_count);
        aoi_app_tick(50);
        render();
        ++refresh_passes;
        if (s_app.page != PAGE_OP) break;
    }
    const int final_op_frame = s_app.op_frame;
    printf("OP_R2_FRAMES unique=%u calls=%u flushes=%u passes=%u final=%d expected=%u\n",
           op_unique, op_calls, atomic_load(&flushes), refresh_passes, final_op_frame,
           (unsigned)pk_local.meta->op_count);
    CHECK(op_unique == pk_local.meta->op_count);
    CHECK(op_calls == pk_local.meta->op_count);
    CHECK(final_op_frame == (int)pk_local.meta->op_count - 1);
    CHECK(refresh_passes == pk_local.meta->op_count);
    if (s_app.page == PAGE_OP) {
        s_app.op_start_us = esp_timer_get_time() - (int64_t)(pk_local.meta->op_duration_ms + 1000LL) * 1000;
        aoi_app_tick(50);
    }
    CHECK(s_app.page==PAGE_GALLERY && s_app.list_cursor==4);
    CHECK(wait_for(owner_free,1500));
    // Skip path.
    show_title(); CHECK(wait_for(audio_on,2000));
    s_app.list_cursor=4; show_gallery(); start_op(); CHECK(wait_for(audio_on,3000));
    key(BSP_BTN_OK,BSP_BTN_CLICK);
    CHECK(s_app.page==PAGE_GALLERY && s_app.list_cursor==4);
    CHECK(wait_for(owner_free,1500));
    // Title BGM restore after gallery/OP.
    show_title(); CHECK(wait_for(audio_on,3000)); CHECK(aoi_audio_track()==AOI_AUDIO_TITLE);
    CHECK(aoi_audio_shutdown()); CHECK(wait_for(owner_free,1500));
    free(blob);
    puts("JOINT OP417+real audio owner+shared arena+UI+skip/gallery/BGM PASS");
    return 0;
}
