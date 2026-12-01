// Actual app/UI/TJpgDec/LVGL, with only the hardware/audio timing boundary stubbed.
#include "../main/aoitori/aoitori_app.c"
#include "nvs.h"
#include <stdlib.h>
#include <assert.h>
_Static_assert(sizeof(void *) == AOI_TEST_POINTER_BYTES, "unexpected host pointer width");
static aoi_pack_t pk;
static uint8_t *blob;
static int64_t clock_us;
static uint16_t framebuffer[320*240], draw[320*12];
static bool audio_ready, audio_playing, audio_failed, stop_failed;
static int audio_track = -1;
static unsigned plays;
static bool gui_available,gui_locked;
static unsigned lock_failures;
int aoi_test_geometry(void);
int aoi_test_corpus(aoi_pack_t *pk);
void aoi_test_op_crc_reset(void);
#define CHECK(c) do { if (!(c)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#c); exit(1); } } while(0)
int64_t esp_timer_get_time(void) { return clock_us; }
bool aoi_audio_init(aoi_pack_t *p) { (void)p; audio_ready=true; return true; }
bool aoi_audio_play(int track, bool loop)
{
    (void)loop;
    if (!audio_ready || audio_failed) return false;
    if (!audio_playing && !aoi_pack_scratch_acquire(&pk,AOI_SCRATCH_AUDIO,17860)) return false;
    audio_playing=true; audio_track=track; ++plays; return true;
}
bool aoi_audio_stop(void)
{
    if (stop_failed) return false;
    aoi_pack_scratch_release(&pk,AOI_SCRATCH_AUDIO);
    audio_playing=false; audio_track=-1; return true;
}
bool aoi_audio_shutdown(void) { audio_ready=false; return aoi_audio_stop(); }
int aoi_audio_track(void) { return audio_track; }
bool aoi_audio_playing(void) { return audio_playing; }
bool aoi_audio_pending(void) { return false; }
bool aoi_audio_fault(void) { return audio_failed; }
void aoi_audio_clear_fault(void) { audio_failed = false; }
uint32_t aoi_audio_samples(void) { return 0; }
uint32_t aoi_audio_packets(void) { return 0; }
uint32_t aoi_audio_last_decode_us(void) { return 0; }
static void flush(lv_display_t *d,const lv_area_t *a,uint8_t *px)
{
    const unsigned stride=lv_display_get_buf_active(d)->header.stride;
    for(int y=a->y1;y<=a->y2;y++) for(int x=a->x1;x<=a->x2;x++)
        if(x>=0&&x<320&&y>=0&&y<240)
            framebuffer[y*320+x]=((uint16_t *)(px+(y-a->y1)*stride))[x-a->x1];
    lv_display_flush_ready(d);
}
static void render(void) { lv_obj_update_layout(s_app.ui.root); lv_refr_now(NULL); }
static void event(unsigned btn,unsigned ev)
{
    clock_us+=1000000; // suppression is tested separately below
    aoi_key_t k={.btn=btn,.ev=ev,.ms=(uint32_t)(clock_us/1000)};
    aoi_app_key(&k); render();
}
static void click(unsigned btn) { event(btn,BSP_BTN_CLICK); event(btn,BSP_BTN_RELEASE); }
static void lng(unsigned btn) { event(btn,BSP_BTN_LONG); event(btn,BSP_BTN_RELEASE); }
static void shot(const char *name)
{
    FILE *f=fopen(name,"wb"); CHECK(f); fprintf(f,"P6\n320 240\n255\n");
    for(unsigned i=0;i<320*240;i++) { unsigned c=framebuffer[i];
        unsigned char p[3]={(unsigned char)(((c>>11)&31)*255/31),
            (unsigned char)(((c>>5)&63)*255/63),(unsigned char)((c&31)*255/31)};
        fwrite(p,1,3,f);
    } fclose(f);
}
static void check_reading(void)
{
    CHECK(s_app.page==PAGE_READ);
    lv_area_t panel,body,name;
    lv_obj_get_coords(s_app.ui.read_panel,&panel);
    lv_obj_get_coords(s_app.ui.body_label,&body);
    lv_obj_get_coords(s_app.ui.name_plate,&name);
    CHECK(panel.y1==180&&panel.y2==239);
    CHECK(body.y1>=180&&body.y2<=239);
    CHECK(name.y2<=179&&name.x2<=167);
    CHECK(s_app.body[0]&&s_app.page_text[0]);
    CHECK(lv_obj_get_self_height(s_app.ui.body_label)<=lv_obj_get_height(s_app.ui.body_label));
}
static bool pump_lock(void *unused)
{ (void)unused; if(!gui_available) {++lock_failures;return false;} gui_locked=true;return true; }
static void pump_unlock(void *unused) { (void)unused; CHECK(gui_locked);gui_locked=false; }
static void pump_key(void *unused,const aoi_key_t *key) { (void)unused;CHECK(gui_locked);aoi_app_key(key); }
static void pump_tick(void *unused,uint32_t ms) { (void)unused;CHECK(gui_locked);aoi_app_tick(ms); }
static void pump_stop(void *unused) { (void)unused;CHECK(gui_locked);aoi_app_force_stop(); }
static void input_pipeline(void)
{
    aoi_input_queue_t q; aoi_input_init(&q); uint32_t seen=0;
    const aoi_input_sink_t sink={.lock=pump_lock,.unlock=pump_unlock,.key=pump_key,
        .tick=pump_tick,.force_stop=pump_stop};
    const aoi_key_t sequence[]={
        {BSP_BTN_OK,BSP_BTN_CLICK,0},{BSP_BTN_OK,BSP_BTN_RELEASE,0},
        {BSP_BTN_UP,BSP_BTN_PRESS,0},{BSP_BTN_UP,BSP_BTN_LONG,0},{BSP_BTN_UP,BSP_BTN_RELEASE,0}};
    for(unsigned i=0;i<5;i++) CHECK(aoi_input_push(&q,&sequence[i]));
    gui_available=false; CHECK(!aoi_input_pump(&q,&sink,NULL,5000,&seen));
    CHECK(aoi_input_count(&q)==5&&lock_failures==1);
    gui_available=true; CHECK(aoi_input_pump(&q,&sink,NULL,5000,&seen));
    CHECK(aoi_input_count(&q)==0&&!s_app.ff&&!gui_locked);
    uint32_t stopped=s_app.frame; aoi_app_tick(5000); CHECK(s_app.frame==stopped);
    s_app.ff=true;
    for(unsigned i=0;i<20;i++) CHECK(aoi_input_push(&q,&sequence[2]));
    CHECK(aoi_input_push(&q,&sequence[4]));
    CHECK(aoi_input_pump(&q,&sink,NULL,5000,&seen));
    CHECK(seen>0&&!s_app.ff&&!s_app.auto_on);
    puts("INPUT actual app pump lock-fail/FIFO/release-before-tick/overflow PASS");
}
static void fonts_and_pagination(void)
{
    FILE *f=fopen("font-oracle.bin","rb"); CHECK(f);
    uint32_t cp; unsigned glyphs=0,bad=0;
    static uint8_t expected[4096];
    while(fread(&cp,4,1,f)==1) {
        uint16_t v[4]; CHECK(fread(v,2,4,f)==4); unsigned w=v[1],h=v[2];
        CHECK(w*h<=sizeof(expected)&&fread(expected,1,w*h,f)==w*h);
        lv_font_glyph_dsc_t g={0}; const lv_font_t *font=v[0]==16?&gal_cjk_16:&gal_cjk_20;
        CHECK(lv_font_get_glyph_dsc(font,&g,cp,0));
        CHECK(g.box_w==w&&g.box_h==h&&g.adv_w==v[3]);
        if(w&&h) {
            lv_draw_buf_t *b=lv_draw_buf_create(w,h,LV_COLOR_FORMAT_A8,LV_STRIDE_AUTO); CHECK(b);
            CHECK(lv_font_get_glyph_bitmap(&g,b));
            bool mismatch=false;
            for(unsigned y=0;y<h;y++) for(unsigned x=0;x<w;x++)
                mismatch|=b->data[y*b->header.stride+x]!=expected[y*w+x];
            if(mismatch&&bad++<3) fprintf(stderr,"FONT MISMATCH U+%04X size%u\n",cp,v[0]);
            lv_draw_buf_destroy(b);
        }
        lv_font_glyph_release_draw_data(&g); ++glyphs;
    }
    fclose(f); printf("FONT actual LVGL decoder %u glyphs: %u mismatches\n",glyphs,bad); CHECK(!bad);
    unsigned pages[2]={0},max_width=0,max_body=0;
    for(unsigned frame=0;frame<pk.meta->frame_count;frame++) {
        char speaker[64],body[512],page[512];
        CHECK(aoi_pack_text(&pk,frame,speaker,sizeof(speaker),body,sizeof(body)));
        unsigned bytes=(unsigned)strlen(body); if(bytes>max_body) max_body=bytes;
        CHECK(bytes<sizeof(s_app.body));
        for(unsigned tier=0;tier<2;tier++) {
            aoi_layout_t lay={304,tier?2:3,16}; size_t pos=0;
            const lv_font_t *font=tier?&gal_cjk_20:&gal_cjk_16;
            for(;;) {
                bool done; size_t next; size_t count=aoi_text_page(body,pos,&lay,glyph_width,(void *)font,page,sizeof(page),&next,&done);
                CHECK(count||done); unsigned width=0,lines=1;
                for(size_t i=0;i<count;) {
                    size_t used; uint32_t ch=aoi_utf8_decode(page+i,count-i,&used); i+=used;
                    if(ch=='\n') { if(width>max_width)max_width=width; CHECK(width<=304); width=0; ++lines; }
                    else width+=lv_font_get_glyph_width(font,ch,0);
                }
                if(width>max_width)max_width=width; CHECK(width<=304&&lines<=lay.max_lines);
                ++pages[tier]; if(done)break; CHECK(next>pos); pos=next;
            }
        }
    }
    printf("REAL_FONT 46987 frames pages16=%u pages20=%u max_width=%u max_body=%u\n",pages[0],pages[1],max_width,max_body);
}
static void music_and_choice(void)
{
    show_title();
    s_app.list_cursor = 3;
    show_gallery();
    CHECK(s_app.page == PAGE_GALLERY);
    unsigned before = plays;
    click(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_MUSIC && s_app.music_cursor == 0);
    CHECK(s_app.list_cursor == 3);
    click(BSP_BTN_OK);
    CHECK(plays == before + 1 && audio_track == 0 && audio_playing);
    click(BSP_BTN_OK);
    CHECK(!audio_playing && s_app.page == PAGE_MUSIC);
    click(BSP_BTN_DOWN);
    CHECK(s_app.music_cursor == 1);
    before = plays;
    click(BSP_BTN_OK);
    CHECK(plays == before + 1 && audio_track == 1 && audio_playing);
    lng(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_GALLERY && !audio_playing);
    printf("MUSIC app cursor path (stub sink) PASS\n");
}

static void choice_page_delta(void)
{
    const aoi_node_t *n = NULL;
    uint16_t choice_node = AOI_NONE16;
    for (uint16_t i = 0; i < pk.meta->node_count; ++i) {
        const aoi_node_t *candidate = aoi_pack_node(&pk, i);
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
    click(BSP_BTN_DOWN);
    CHECK(s_app.page == PAGE_CHOICE && s_app.choice_cursor == 1);
    CHECK(s_app.ui.content == content);
    CHECK(s_app.ui.rows[0] == row0 && s_app.ui.rows[1] == row1);
    CHECK(lv_obj_get_child_cnt(content) == children);
    CHECK(!strcmp(body, s_app.body));
    unsigned changed = 0;
    for (unsigned i = 0; i < 320 * 240; ++i) changed += framebuffer[i] != before[i];
    CHECK(changed > 0 && changed < 40000);
    click(BSP_BTN_UP);
    CHECK(s_app.choice_cursor == 0 && s_app.ui.content == content);
    lng(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_READ);
    printf("CHOICE delta changed=%u objects-preserved PASS\n", changed);
}



static void recall_save_isolation(void)
{
    // Pre-seed a normal auto progress and a manual slot, then prove scene-recall
    // preview cannot overwrite either one through the menu or a forced PAGE_SAVE.
    show_title();
    s_app.fault[0] = 0;
    s_app.title_cursor = 0;
    draw_title_menu();
    click(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_READ);
    CHECK(write_progress(true, NULL) == SAVE_OK);
    aoi_save_t auto0; CHECK(aoi_store_load_progress(&auto0));

    lng(BSP_BTN_OK); CHECK(s_app.page == PAGE_MENU);
    click(BSP_BTN_DOWN); CHECK(s_app.list_cursor == 1);
    click(BSP_BTN_OK); CHECK(s_app.page == PAGE_SAVE);
    click(BSP_BTN_OK);
    aoi_save_t slot0; CHECK(aoi_store_load_slot(0, &slot0));
    lng(BSP_BTN_OK);
    lng(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_READ);
    const unsigned writes0 = aoi_test_nvs_writes;

    show_title(); s_app.fault[0] = 0; s_app.list_cursor = 0; show_gallery();
    click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_CHAPTERS && s_app.chapter_count > 0);
    click(BSP_BTN_OK); CHECK(s_app.page == PAGE_READ && s_app.preview);

    // Preview menu: the save row is disabled and cannot open PAGE_SAVE.
    lng(BSP_BTN_OK); CHECK(s_app.page == PAGE_MENU);
    click(BSP_BTN_DOWN); CHECK(s_app.list_cursor == 1);
    click(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_MENU);
    CHECK(aoi_test_nvs_writes == writes0);

    // Defense in depth: even a forced PAGE_SAVE must not write a slot.
    s_app.page = PAGE_SAVE; s_app.slot_cursor = 0; activate_row();
    CHECK(s_app.page == PAGE_SAVE);
    CHECK(aoi_test_nvs_writes == writes0);
    aoi_save_t slot0b; CHECK(aoi_store_load_slot(0, &slot0b));
    CHECK(slot0b.frame == slot0.frame && slot0b.flags == slot0.flags &&
          slot0b.node == slot0.node && slot0b.chunk == slot0.chunk);
    s_app.page = PAGE_READ;
    aoi_ui_reading(&s_app.ui, s_app.speaker, s_app.shown, s_app.auto_on);

    // Natural end return leaves both records unchanged.
    unsigned guard = 0;
    while (s_app.page == PAGE_READ && guard++ < 20000) advance_page();
    CHECK(s_app.page == PAGE_ENDING && s_app.preview);
    lng(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_CHAPTERS && s_app.fault[0] == 0);
    aoi_save_t auto1, slot1a;
    CHECK(aoi_store_load_progress(&auto1)); CHECK(aoi_store_load_slot(0, &slot1a));
    CHECK(auto1.frame == auto0.frame && auto1.flags == auto0.flags);
    CHECK(slot1a.frame == slot0.frame && slot1a.flags == slot0.flags);
    CHECK(aoi_test_nvs_writes == writes0);

    // Menu return leaves both records unchanged.
    click(BSP_BTN_OK); CHECK(s_app.page == PAGE_READ && s_app.preview);
    lng(BSP_BTN_OK); CHECK(s_app.page == PAGE_MENU);
    for (int i = 0; i < 5; ++i) click(BSP_BTN_DOWN);
    CHECK(s_app.list_cursor == 5);
    click(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_TITLE && !s_app.preview && s_app.fault[0] == 0);
    aoi_save_t auto2, slot2a;
    CHECK(aoi_store_load_progress(&auto2)); CHECK(aoi_store_load_slot(0, &slot2a));
    CHECK(auto2.frame == auto0.frame && auto2.flags == auto0.flags);
    CHECK(slot2a.frame == slot0.frame && slot2a.flags == slot0.flags);
    CHECK(aoi_test_nvs_writes == writes0);

    // Normal story manual save still works after leaving recall.
    s_app.title_cursor = 0; draw_title_menu(); click(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_READ);
    lng(BSP_BTN_OK); click(BSP_BTN_DOWN); click(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_SAVE);
    click(BSP_BTN_DOWN); click(BSP_BTN_OK);
    aoi_save_t slot1; CHECK(aoi_store_load_slot(1, &slot1));
    CHECK(aoi_test_nvs_writes > writes0);
    puts("RECALL save isolation and normal save PASS");
}

static void recall_return_paths(void)
{
    // Gallery scene-recall preview: natural end and long-press exit via the
    // reading menu must both return without turning SAVE_SKIPPED into a
    // global read fault.
    show_title();
    s_app.fault[0] = 0;
    s_app.list_cursor = 0;
    show_gallery();
    click(BSP_BTN_DOWN);
    click(BSP_BTN_DOWN);
    click(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_CHAPTERS && s_app.chapter_count > 0);

    const unsigned writes = aoi_test_nvs_writes;
    const uint16_t unlock = s_app.unlock;
    click(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_READ && s_app.preview);
    unsigned guard = 0;
    while (s_app.page == PAGE_READ && guard++ < 20000) advance_page();
    CHECK(s_app.page == PAGE_ENDING && s_app.preview);
    lng(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_CHAPTERS && s_app.fault[0] == 0);

    click(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_READ && s_app.preview);
    lng(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_MENU);
    for (int i = 0; i < 5; ++i) click(BSP_BTN_DOWN);
    CHECK(s_app.list_cursor == 5);
    click(BSP_BTN_OK);
    CHECK(s_app.page == PAGE_TITLE && !s_app.preview && s_app.fault[0] == 0);
    CHECK(aoi_test_nvs_writes == writes && s_app.unlock == unlock);
    puts("RECALL natural-end and long-exit return PASS");
}

int main(int argc,char **argv)
{
    setvbuf(stdout,NULL,_IONBF,0);
    CHECK(argc==2);
    FILE *f=fopen(argv[1],"rb"); CHECK(f); fseek(f,0,SEEK_END); long n=ftell(f); rewind(f);
    blob=malloc((size_t)n); CHECK(blob&&fread(blob,1,(size_t)n,f)==(size_t)n); fclose(f);
    char err[96]; CHECK(aoi_pack_load(&pk,blob,(uint32_t)n,err,sizeof(err)));
    CHECK(aoi_store_init());
    aoi_settings_t settings,loaded; aoi_store_defaults(&settings); settings.font_size=20;
    CHECK(aoi_store_save_settings(&settings)&&aoi_store_load_settings(&loaded)&&loaded.font_size==20);
    uint16_t bits=0; CHECK(aoi_store_save_unlock(7)&&aoi_store_load_unlock(&bits)&&bits==7);
    CHECK(aoi_store_save_unlock(0)); aoi_store_defaults(&settings); CHECK(aoi_store_save_settings(&settings));
    CHECK(aoi_test_geometry()==0);
    lv_init();
    lv_display_t *d=lv_display_create(320,240); CHECK(d);
    lv_display_set_color_format(d,LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d,draw,NULL,sizeof(draw),LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,flush);
    fonts_and_pagination();
    lv_mem_monitor_t initial; lv_mem_monitor(&initial);
    fprintf(stderr,"LVGL before UI free=%u largest=%u\n",(unsigned)initial.free_size,(unsigned)initial.free_biggest_size);
    CHECK(aoi_audio_init(&pk)); CHECK(aoi_app_init(&pk,NULL));
    fprintf(stderr,"app_init returned page=%d\n",s_app.page); render();
    fprintf(stderr,"first render returned\n");
    CHECK(s_app.page==PAGE_TITLE&&audio_playing&&plays==1); shot("01-title.ppm");
    fprintf(stderr,"title screenshot done\n");
    CHECK(aoi_audio_stop()); CHECK(aoi_test_corpus(&pk)==0); show_title(); render();
    click(BSP_BTN_OK); check_reading(); CHECK(!audio_playing&&pk.scratch_owner==0);
    input_pipeline();
    lng(BSP_BTN_OK); CHECK(s_app.page==PAGE_MENU);
    click(BSP_BTN_DOWN); CHECK(s_app.list_cursor==1);
    CHECK(lv_color_eq(lv_obj_get_style_bg_color(s_app.ui.rows[1],0),lv_color_hex(0x173A47)));
    lng(BSP_BTN_UP); CHECK(s_app.page==PAGE_MENU&&s_app.list_cursor==1);
    lng(BSP_BTN_DOWN); CHECK(s_app.page==PAGE_MENU&&s_app.list_cursor==1);
    click(BSP_BTN_OK); CHECK(s_app.page==PAGE_SAVE);
    click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); CHECK(s_app.slot_cursor==2);
    click(BSP_BTN_OK); aoi_save_t sv;
    CHECK(aoi_store_load_slot(2,&sv)&&!aoi_store_load_slot(0,&sv));
    lng(BSP_BTN_OK); lng(BSP_BTN_OK); check_reading();
    uint32_t old=s_app.frame; event(BSP_BTN_UP,BSP_BTN_LONG); CHECK(s_app.frame==old+1&&s_app.ff);
    aoi_app_tick(5000); CHECK(s_app.frame==old+2);
    event(BSP_BTN_UP,BSP_BTN_RELEASE); old=s_app.frame; aoi_app_tick(5000);
    CHECK(!s_app.ff&&s_app.frame==old);
    lng(BSP_BTN_OK); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK);
    CHECK(s_app.page==PAGE_LOAD); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN);
    CHECK(s_app.slot_cursor==3); click(BSP_BTN_OK); check_reading(); CHECK(s_app.frame==sv.frame);
    lng(BSP_BTN_OK); for(int i=0;i<4;i++) click(BSP_BTN_DOWN); click(BSP_BTN_OK);
    CHECK(s_app.page==PAGE_SETTINGS); click(BSP_BTN_OK); CHECK(s_app.settings.font_size==20);
    lng(BSP_BTN_OK); lng(BSP_BTN_OK); check_reading();
    CHECK(lv_obj_get_height(s_app.ui.body_label)==48); shot("02-reading-large.ppm");
    // Fitted long name, real 3-line/2-line glyph metrics, empty speaker.
    aoi_ui_set_font(&s_app.ui,16);
    aoi_ui_reading(&s_app.ui,"非常长的角色姓名测试ABCDEFGHIJ","第一行\n第二行\n第三行",true);
    render(); lv_area_t bounds; lv_obj_get_coords(s_app.ui.name_plate,&bounds);
    CHECK(bounds.x2<=167&&bounds.y2<=179);
    CHECK(lv_obj_get_self_height(s_app.ui.body_label)==54);
    CHECK(lv_obj_is_visible(s_app.ui.auto_label)); shot("03-reading-three.ppm");
    aoi_ui_reading(&s_app.ui,"","正文",false); render();
    CHECK(!lv_obj_is_visible(s_app.ui.name_label));
    music_and_choice();
    choice_page_delta();
    // Gallery OP has no VM/history/unlock/NVS side effects.
    show_title(); s_app.list_cursor=4; show_gallery();
    uint32_t frame=s_app.frame; uint16_t unlock=s_app.unlock;
    unsigned writes=aoi_test_nvs_writes; uint8_t history=s_app.hist_count;
    start_op(); CHECK(s_app.page==PAGE_OP&&audio_playing);
    render(); shot("04-op-first.ppm");
    const int64_t start=s_app.op_start_us;
    for(unsigned i=1;i<=pk.meta->op_count;i++) {
        clock_us=start+((int64_t)i*pk.meta->op_duration_ms*1000/pk.meta->op_count);
        aoi_app_tick(50);
        if(i==pk.meta->op_count/2) { render(); shot("05-op-mid.ppm"); }
    }
    CHECK(s_app.page==PAGE_GALLERY&&s_app.list_cursor==4&&!audio_playing);
    CHECK(s_app.frame==frame&&s_app.unlock==unlock&&s_app.hist_count==history&&aoi_test_nvs_writes==writes);
    start_op(); click(BSP_BTN_OK); CHECK(s_app.page==PAGE_GALLERY);
    start_op(); audio_failed=true; click(BSP_BTN_OK);
    CHECK(s_app.page==PAGE_FAULT&&!audio_playing);
    for(unsigned i=0;i<320*180;i++) CHECK(aoi_gfx_pixels()[i]==0);
    CHECK(s_app.frame==frame&&s_app.unlock==unlock&&aoi_test_nvs_writes==writes);
    audio_failed=false; show_title(); s_app.list_cursor=4; show_gallery(); start_op();
    audio_failed=true; clock_us+=pk.meta->op_duration_ms*1000LL; aoi_app_tick(50);
    CHECK(s_app.page==PAGE_FAULT&&aoi_test_nvs_writes==writes);
    audio_failed=false; show_title(); stop_failed=true;
    CHECK(!load_frame(0,false)&&s_app.page==PAGE_FAULT);
    stop_failed=false; aoi_audio_stop();
    // Export a real named story frame (not the controlled three-line fixture).
    s_app.settings.font_size=16; s_app.settings.text_speed=0;
    aoi_ui_set_font(&s_app.ui,16);
    bool illustrated=false;
    for(uint32_t i=0;i<pk.meta->frame_count;i++) {
        char speaker[64],body[512]; uint16_t bg; uint8_t count;
        CHECK(aoi_pack_text(&pk,i,speaker,sizeof(speaker),body,sizeof(body)));
        if(!speaker[0]||!aoi_pack_visual_record(&pk,aoi_pack_visual_at(&pk,i),&bg,&count,NULL)||!count)continue;
        aoi_visual_inst_t p; CHECK(aoi_pack_visual_inst(&pk,aoi_pack_visual_at(&pk,i),0,&p));
        if(p.x<0||p.y<0)continue;
        CHECK(load_frame(i,true)); render(); check_reading(); shot("06-story.ppm");
        printf("STORY actual named illustration frame=%u\n",(unsigned)i); illustrated=true; break;
    }
    CHECK(illustrated);
    recall_save_isolation();
    recall_return_paths();
    lv_mem_monitor_t m; lv_mem_monitor(&m);
    printf("RUNTIME app/menu/slot2/load/FF/release/font/name/417 OP/fault PASS; pool_free=%u\n",(unsigned)m.free_size);
    aoi_app_shutdown(); free(blob); return 0;
}
