#include "../main/aoitori/aoitori_app.c"
#include "bsp_audio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include <windows.h>
#include <stdatomic.h>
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
esp_err_t bsp_audio_init(void) { return ESP_OK; }
esp_err_t bsp_audio_set_format(uint32_t hz, uint8_t bits, uint8_t ch) {
    CHECK(hz==48000 && bits==16 && ch==1); atomic_fetch_add(&fmt_ok,1); return ESP_OK;
}
void bsp_audio_set_volume(uint8_t percent) { (void)percent; }
esp_err_t bsp_audio_write(const void *data, size_t bytes) {
    CHECK(data && bytes);
    atomic_fetch_add(&writes,1); atomic_fetch_add(&samples,(unsigned)bytes/2); return ESP_OK;
}
static uint16_t framebuffer[320*240], draw[320*12];
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
    const unsigned stride=lv_display_get_buf_active(d)->header.stride;
    for(int y=a->y1;y<=a->y2;y++) for(int x=a->x1;x<=a->x2;x++)
        if(x>=0&&x<320&&y>=0&&y<240) framebuffer[y*320+x]=((uint16_t*)(px+(y-a->y1)*stride))[x-a->x1];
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
static void music_choice_real(void)
{
    show_title();
    CHECK(wait_for(audio_on, 3000));
    CHECK(aoi_audio_track() == AOI_AUDIO_TITLE);
    s_app.list_cursor = 3;
    show_gallery();
    const unsigned writes0 = (unsigned)atomic_load(&writes);
    key(BSP_BTN_OK, BSP_BTN_CLICK);
    CHECK(s_app.page == PAGE_MUSIC && s_app.music_cursor == 0);
    CHECK(s_app.list_cursor == 3);
    key(BSP_BTN_OK, BSP_BTN_CLICK);
    CHECK(wait_for(audio_on, 3000));
    CHECK(aoi_audio_track() == 0);
    CHECK(s_app.pk->scratch_owner == AOI_SCRATCH_AUDIO);
    CHECK(aoi_audio_samples() > 0);
    CHECK((unsigned)atomic_load(&writes) > writes0);
    key(BSP_BTN_OK, BSP_BTN_CLICK);
    CHECK(wait_for(owner_free, 1500));
    CHECK(!aoi_audio_playing());
    key(BSP_BTN_DOWN, BSP_BTN_CLICK);
    CHECK(s_app.music_cursor == 1);
    key(BSP_BTN_OK, BSP_BTN_CLICK);
    CHECK(wait_for(audio_on, 3000));
    CHECK(aoi_audio_track() == 1 && aoi_audio_samples() > 0);
    key(BSP_BTN_OK, BSP_BTN_LONG);
    CHECK(s_app.page == PAGE_GALLERY);
    CHECK(wait_for(owner_free, 1500));
    printf("MUSIC real owner track=1 samples=%u writes=%u PASS\n",
           (unsigned)aoi_audio_samples(), (unsigned)atomic_load(&writes));
}

static void choice_real(void)
{
    const aoi_node_t *n = NULL;
    uint16_t choice_node = AOI_NONE16;
    for (uint16_t i = 0; i < s_app.pk->meta->node_count; ++i) {
        const aoi_node_t *candidate = aoi_pack_node(s_app.pk, i);
        if (candidate && candidate->choice_count) {
            n = candidate;
            choice_node = i;
            break;
        }
    }
    CHECK(n != NULL && choice_node != AOI_NONE16);
    CHECK(load_frame(n->first_frame, false));
    s_app.node = choice_node;
    CHECK(finish_node());
    CHECK(s_app.page == PAGE_CHOICE);
    lv_obj_t *content = s_app.ui.content;
    lv_obj_t *row0 = s_app.ui.rows[0];
    lv_obj_t *row1 = s_app.ui.rows[1];
    const uint32_t children = lv_obj_get_child_cnt(content);
    char body[384];
    snprintf(body, sizeof(body), "%s", s_app.body);
    static uint16_t before[320 * 240];
    render();
    memcpy(before, framebuffer, sizeof(before));
    key(BSP_BTN_DOWN, BSP_BTN_CLICK);
    CHECK(s_app.page == PAGE_CHOICE && s_app.choice_cursor == 1);
    CHECK(s_app.ui.content == content);
    CHECK(s_app.ui.rows[0] == row0 && s_app.ui.rows[1] == row1);
    CHECK(lv_obj_get_child_cnt(content) == children);
    CHECK(!strcmp(body, s_app.body));
    unsigned changed = 0;
    for (unsigned i = 0; i < 320 * 240; ++i) changed += framebuffer[i] != before[i];
    CHECK(changed > 0 && changed < 40000);
    key(BSP_BTN_UP, BSP_BTN_CLICK);
    CHECK(s_app.choice_cursor == 0 && s_app.ui.content == content);
    key(BSP_BTN_OK, BSP_BTN_LONG);
    CHECK(s_app.page == PAGE_READ);
    printf("CHOICE delta changed=%u objects-preserved PASS\n", changed);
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
    music_choice_real();
    choice_real();
    // OP 417 frames with the real audio worker/owner and real UI.
    show_title(); CHECK(wait_for(audio_on,2000));
    s_app.list_cursor=4; show_gallery(); start_op();
    CHECK(wait_for(audio_on,3000));
    render();
    for (unsigned i=0; i < pk_local.meta->op_count; ++i) {
        s_app.op_start_us = esp_timer_get_time() - (int64_t)((i+1) * pk_local.meta->op_duration_ms * 1000LL / pk_local.meta->op_count);
        aoi_app_tick(50);
        if (i==0 || i==pk_local.meta->op_count/2 || i+1==pk_local.meta->op_count) render();
        if (s_app.page != PAGE_OP) break;
    }
    if (s_app.page == PAGE_OP) {
        s_app.op_start_us = esp_timer_get_time() - (int64_t)(pk_local.meta->op_duration_ms + 1000LL) * 1000;
        aoi_app_tick(50);
    }
    CHECK(s_app.page==PAGE_GALLERY && s_app.list_cursor==4);
    CHECK(wait_for(owner_free,1500));
    // Skip path.
    show_title(); CHECK(wait_for(audio_on,2000));
    s_app.list_cursor=4; show_gallery(); start_op(); CHECK(wait_for(audio_on,3000));
    Sleep(500); // clear the deliberate 450 ms long-press click suppression
    key(BSP_BTN_OK,BSP_BTN_CLICK);
    if (s_app.page != PAGE_GALLERY)
        fprintf(stderr, "skip fail page=%d fault=%d playing=%d track=%d\n",
                (int)s_app.page, (int)aoi_audio_fault(), (int)aoi_audio_playing(), aoi_audio_track());
    CHECK(s_app.page==PAGE_GALLERY && s_app.list_cursor==4);
    CHECK(wait_for(owner_free,1500));
    // Title BGM restore after gallery/OP.
    show_title(); CHECK(wait_for(audio_on,3000)); CHECK(aoi_audio_track()==AOI_AUDIO_TITLE);
    CHECK(aoi_audio_shutdown()); CHECK(wait_for(owner_free,1500));
    free(blob);
    puts("JOINT OP417+real audio owner+shared arena+UI+skip/gallery/BGM PASS");
    return 0;
}
