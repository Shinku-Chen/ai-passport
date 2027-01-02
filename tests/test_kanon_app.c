// tests/test_kanon_app.c -- Host test of Kanon reader: start page, three-key semantics,
// 30 slots, chapter/1B preview isolation, CG gallery lock, CG recall isolation, music.
#define AIR_PROGRESS_MAGIC 0x4B4E5052u
#include "air_app.h"
#include "air_audio.h"
#include "air_image.h"
#include "air_op_dma.h"
#include "air_store.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "lvgl.h"
#include "kanon_witness_plans.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const lv_font_t air_cjk_16;
const lv_font_t air_cjk_20;
static air_app_t *g_app;
static int g_fails;
static int g_progress_saves, g_auto_writes, g_settings_saves;
static int g_audio_kind = -1; static bool g_audio_playing; static bool g_audio_loop;
static char g_notice[96];
static char g_title_progress[64];
static int g_rows_count;
static char g_rows_text[AIR_UI_ROWS][96];
static char g_rows_preview[AIR_UI_ROWS][96];
static char g_ending_title[96];

static void copy_str(char *d, size_t c, const char *s){ if(!d||!c)return; if(!s){d[0]=0;return;} size_t n=strlen(s); if(n>=c)n=c-1; memcpy(d,s,n); d[n]=0; }
static void capture_rows(const air_ui_row_t *rows, int count){
    g_rows_count=count; if(count>AIR_UI_ROWS)count=AIR_UI_ROWS;
    for(int i=0;i<AIR_UI_ROWS;i++){ g_rows_text[i][0]=0; g_rows_preview[i][0]=0; }
    if(!rows)return;
    for(int i=0;i<count;i++){ copy_str(g_rows_text[i],sizeof(g_rows_text[i]),rows[i].text); copy_str(g_rows_preview[i],sizeof(g_rows_preview[i]),rows[i].preview); }
}
/* UI stubs */
bool air_ui_create(air_ui_t *ui, uint16_t *pixels, const lv_font_t *fs, const lv_font_t *fl){ (void)fs;(void)fl; if(!ui)return false; memset(ui,0,sizeof(*ui)); ui->canvas.pixels=pixels; ui->canvas.canvas_h=AIR_CANVAS_H; return true; }
void air_ui_show_page(air_ui_t *ui, air_page_t page){ (void)ui;(void)page; }
void air_ui_set_chapter(air_ui_t *ui, const char *t){ (void)ui;(void)t; }
void air_ui_set_battery(air_ui_t *ui, int p){ (void)ui;(void)p; }
void air_ui_set_auto(air_ui_t *ui, bool a, bool f){ (void)ui;(void)a;(void)f; }
void air_ui_set_panel_opacity(air_ui_t *ui, int l){ (void)ui;(void)l; }
void air_ui_set_font_scale(air_ui_t *ui, bool l){ (void)ui;(void)l; }
void air_ui_set_game(air_ui_t *ui, const char *s, const char *t, int p, int n){ (void)ui;(void)s;(void)t;(void)p;(void)n; }
void air_ui_set_text(air_ui_t *ui, const char *t){ (void)ui;(void)t; }
void air_ui_set_speaker(air_ui_t *ui, const char *s){ (void)ui;(void)s; }
void air_ui_set_page(air_ui_t *ui, int p, int n){ (void)ui;(void)p;(void)n; }
void air_ui_set_rows(air_ui_t *ui, air_list_style_t st, const char *ti, const char *su, const char *fo, const air_ui_row_t *rows, int count, int sel){ (void)ui;(void)st;(void)ti;(void)su;(void)fo;(void)sel; capture_rows(rows,count); }
void air_ui_set_window(air_ui_t *ui, air_list_style_t st, const char *ti, const char *su, const char *fo, const air_ui_row_t *rows, int vis, int first, int total, int sel){ (void)ui;(void)st;(void)ti;(void)su;(void)fo;(void)first;(void)total;(void)sel; capture_rows(rows,vis); }
void air_ui_set_choice_rows(air_ui_t *ui, const air_ui_row_t *rows, int count, int sel){ (void)ui;(void)sel; capture_rows(rows,count); }
void air_ui_set_title_rows(air_ui_t *ui, const air_ui_row_t *rows, int count, int sel, const char *progress){ (void)ui;(void)sel; copy_str(g_title_progress,sizeof(g_title_progress),progress); capture_rows(rows,count); }
void air_ui_set_cg(air_ui_t *ui, const char *c, const char *h){ (void)ui;(void)c;(void)h; }
void air_ui_set_panel_hidden(air_ui_t *ui, bool h){ (void)ui;(void)h; }
void air_ui_op_begin(air_ui_t *ui){ (void)ui; }
void air_ui_op_end(air_ui_t *ui){ (void)ui; }
void air_ui_set_ending(air_ui_t *ui, const char *t, const char *b){ (void)ui;(void)b; copy_str(g_ending_title,sizeof(g_ending_title),t); }
void air_ui_set_error(air_ui_t *ui, const char *t){ (void)ui;(void)t; }
void air_ui_set_notice(air_ui_t *ui, const char *t){ (void)ui; copy_str(g_notice,sizeof(g_notice),t); }
void air_ui_hide_notice(air_ui_t *ui){ (void)ui; g_notice[0]=0; }
void air_ui_set_help(air_ui_t *ui, const char *t){ (void)ui;(void)t; }
void air_ui_scroll(air_ui_t *ui, int dy){ (void)ui;(void)dy; }
int air_ui_row_count(const air_ui_t *ui){ (void)ui; return g_rows_count; }
int air_ui_row_selected(const air_ui_t *ui){ (void)ui; return 0; }
/* store stubs */
static air_progress_t g_prog; static air_save_t g_slots[AIR_SLOT_COUNT]; static air_save_t g_auto; static bool g_slot_ok[AIR_SLOT_COUNT], g_auto_ok;
bool air_store_init(air_store_t *s){ if(!s)return false; memset(s,0,sizeof(*s)); s->available=true; s->settings.text_speed=1; s->settings.auto_speed=1; s->settings.volume=70; s->settings.panel_opacity=2; memset(&g_prog,0,sizeof(g_prog)); g_prog.magic=AIR_PROGRESS_MAGIC; g_prog.version=1; memcpy(&s->progress,&g_prog,sizeof(g_prog)); return true; }
void air_store_default_settings(air_settings_t *s){ if(s){memset(s,0,sizeof(*s)); s->text_speed=1; s->auto_speed=1; s->volume=70; s->panel_opacity=2;} }
void air_store_default_progress(air_progress_t *p){ if(p){memset(p,0,sizeof(*p)); p->magic=AIR_PROGRESS_MAGIC; p->version=1;} }
bool air_store_save_settings(air_store_t *s){ (void)s; g_settings_saves++; return true; }
bool air_store_save_progress(air_store_t *s){ if(!s)return false; g_prog=s->progress; g_progress_saves++; return true; }
bool air_store_write_slot(air_store_t *s,int slot,const air_save_t *v){ (void)s; if(slot<0||slot>=AIR_SLOT_COUNT)return false; g_slots[slot]=*v; g_slot_ok[slot]=true; return true; }
bool air_store_read_slot(air_store_t *s,int slot,air_save_t *v){ (void)s; if(slot<0||slot>=AIR_SLOT_COUNT||!g_slot_ok[slot])return false; *v=g_slots[slot]; return true; }
bool air_store_write_auto(air_store_t *s,const air_save_t *v){ (void)s; g_auto=*v; g_auto_ok=true; g_auto_writes++; return true; }
bool air_store_read_auto(air_store_t *s,air_save_t *v){ (void)s; if(!g_auto_ok)return false; *v=g_auto; return true; }
bool air_store_slot_exists(air_store_t *s,int slot){ (void)s; return slot>=0&&slot<AIR_SLOT_COUNT&&g_slot_ok[slot]; }
bool air_store_auto_exists(air_store_t *s){ (void)s; return g_auto_ok; }
void air_store_clear_slot(air_store_t *s,int slot){ (void)s; if(slot>=0&&slot<AIR_SLOT_COUNT)g_slot_ok[slot]=false; }
const char *air_store_pkg_prefix(void){ return "k"; }
/* audio/image/bsp stubs */
bool air_audio_init(void){ return true; }
void air_audio_play(const air_pack_t *p,uint8_t kind,bool loop,uint8_t vol){ (void)p;(void)vol; g_audio_kind=kind; g_audio_playing=true; g_audio_loop=loop; }
void air_audio_stop(void){ g_audio_playing=false; }
bool air_audio_playing(void){ return g_audio_playing; }
void air_audio_set_volume(uint8_t v){ (void)v; }
void air_image_clear(air_canvas_t *i){ (void)i; }
bool air_image_scene_vis(air_canvas_t *i,const air_pack_t *p,uint16_t bg,uint16_t sp){ (void)i;(void)p;(void)bg;(void)sp; return true; }
bool air_image_stage(air_canvas_t *i,const air_pack_t *p,uint16_t img){ (void)i;(void)p;(void)img; return true; }
bool air_image_start_logo(air_canvas_t *i,const air_pack_t *p,uint16_t img){ (void)i;(void)p;(void)img; return true; }
bool air_image_cg(air_canvas_t *i,const air_pack_t *p,uint16_t img){ (void)i;(void)p;(void)img; return true; }
bool air_image_op(air_canvas_t *i,const air_pack_t *p,uint16_t img){ (void)i;(void)p;(void)img; return true; }
int bsp_battery_soc(void){ return 100; }
bool bsp_lvgl_redraw_all(uint32_t t){ (void)t; return true; }
bool bsp_lvgl_request_redraw(void){ return true; }
esp_err_t bsp_display_raw_claim(void){ return ESP_OK; }
esp_err_t bsp_display_raw_submit_nowait(int y,int r,const void *p){ (void)y;(void)r;(void)p; return ESP_OK; }
esp_err_t bsp_display_raw_drain(unsigned t,uint32_t ms){ (void)t;(void)ms; return ESP_OK; }
esp_err_t bsp_display_raw_release(void){ return ESP_OK; }
void esp_restart(void){ fprintf(stderr,"unexpected restart\n"); exit(97); }

static void key(uint8_t btn, uint8_t ev){ air_key_t k={btn,ev}; air_app_key(g_app,&k); }
static void click(uint8_t btn){ key(btn,BSP_BTN_CLICK); }
static void reset_writes(void){ g_progress_saves=0; g_auto_writes=0; g_settings_saves=0; }
static unsigned char *load(const char *p,size_t *n){ FILE*f=fopen(p,"rb"); if(!f)return NULL; fseek(f,0,SEEK_END); *n=ftell(f); fseek(f,0,SEEK_SET); unsigned char*b=malloc(*n); if(!b){fclose(f);return NULL;} if(fread(b,1,*n,f)!=*n){free(b);fclose(f);return NULL;} fclose(f); return b; }
#define CHECK(c,...) do{ if(!(c)){ fprintf(stderr,"FAIL: "); fprintf(stderr,__VA_ARGS__); fprintf(stderr,"\n"); g_fails++; } }while(0)

static bool cg_any_viewed(const air_app_t *app)
{
    for (unsigned i = 0; i < AIR_CG_WORDS; ++i) if (app->store.progress.cg_viewed[i]) return true;
    return false;
}
int main(int argc,char**argv){
    if(argc<2){fprintf(stderr,"usage: %s pack\n",argv[0]);return 2;}
    size_t n=0; unsigned char*b=load(argv[1],&n); if(!b)return 2;
    g_app=calloc(1,sizeof(*g_app));
    CHECK(air_app_init(g_app,b,(uint32_t)n),"init");
    CHECK(g_app->page==AIR_APP_START,"start page first");
    CHECK(g_app->pack.meta.node_count==1349,"pack nodes 1349");
    CHECK(AIR_ART_W==320 && AIR_ART_H==180 && AIR_PANEL_Y==180 && AIR_PANEL_READ_H==60,"320x180 stage + 60px band");
    CHECK(AIR_LAYOUT_16.lines_per_page==3 && AIR_LAYOUT_16.px==16,"16px 3-line layout");
    CHECK(AIR_LAYOUT_20.px==20 && AIR_LAYOUT_20.lines_per_page==2,"20px dual font layout");
    CHECK(g_app->pack.meta.ending_count==11,"pack endings 11");
    CHECK(g_app->pack.meta.gallery_group_count==152,"pack 152 groups");
    CHECK(g_app->pack.meta.memory_count==152,"pack 152 memories");
    CHECK(g_app->pack.meta.chapter_count==24,"pack 24 chapters incl extras");
    // start page ignores non-OK short key; OK enters title
    click(BSP_BTN_UP); click(BSP_BTN_DOWN); CHECK(g_app->page==AIR_APP_START,"start ignores up/down");
    click(BSP_BTN_OK);
    CHECK(g_app->page==AIR_APP_TITLE,"title page");
    CHECK(g_audio_playing && g_audio_kind==AIR_AUDIO_TITLE && g_audio_loop,"title bgm starts looping");

    // new game & typing short press advances immediately
    reset_writes();
    click(BSP_BTN_OK);
    CHECK(g_app->page==AIR_APP_GAME,"new game enters game");
    CHECK(!g_audio_playing,"game stops title bgm");
    air_engine_view_t v; air_engine_view(&g_app->engine,&g_app->pack,&v);
    uint16_t f0=v.frame; int p0=g_app->page_index;
    g_app->typing=true;
    click(BSP_BTN_OK);
    air_engine_view(&g_app->engine,&g_app->pack,&v);
    CHECK(g_app->page==AIR_APP_CHOICE || v.frame!=f0 || g_app->page_index>p0 || g_app->page!=AIR_APP_GAME,"typing short press advances");
    // double-click advances & release does nothing
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK); click(BSP_BTN_OK);
    g_app->typing=false; air_engine_view(&g_app->engine,&g_app->pack,&v); f0=v.frame; p0=g_app->page_index;
    key(BSP_BTN_OK,BSP_BTN_DOUBLE);
    air_engine_view(&g_app->engine,&g_app->pack,&v);
    CHECK(g_app->page==AIR_APP_CHOICE || v.frame!=f0 || g_app->page_index!=p0 || g_app->page!=AIR_APP_GAME,"double click advances");
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK); click(BSP_BTN_OK);
    g_app->typing=false; air_engine_view(&g_app->engine,&g_app->pack,&v); f0=v.frame; p0=g_app->page_index;
    key(BSP_BTN_OK,BSP_BTN_RELEASE);
    air_engine_view(&g_app->engine,&g_app->pack,&v);
    CHECK(v.frame==f0 && g_app->page_index==p0 && g_app->page==AIR_APP_GAME,"release adds no advance");

    // long DOWN toggles auto; short DOWN exits auto and advances in same press
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK); click(BSP_BTN_OK);
    g_app->typing=false; air_engine_view(&g_app->engine,&g_app->pack,&v); f0=v.frame; p0=g_app->page_index;
    key(BSP_BTN_DOWN,BSP_BTN_LONG); CHECK(g_app->auto_mode,"long down enables auto");
    click(BSP_BTN_DOWN);
    CHECK(!g_app->auto_mode,"short key exits auto");
    air_engine_view(&g_app->engine,&g_app->pack,&v);
    CHECK(g_app->page==AIR_APP_CHOICE || v.frame!=f0 || g_app->page_index!=p0 || g_app->page!=AIR_APP_GAME,"auto exit advances same key");

    // long UP fast forward stops at choice; release stops and does not advance
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK); click(BSP_BTN_OK);
    g_app->typing=false; air_engine_view(&g_app->engine,&g_app->pack,&v); f0=v.frame; p0=g_app->page_index;
    key(BSP_BTN_UP,BSP_BTN_LONG); CHECK(g_app->fast_forward,"long up ff on");
    key(BSP_BTN_UP,BSP_BTN_RELEASE); CHECK(!g_app->fast_forward,"release stops ff");
    air_engine_view(&g_app->engine,&g_app->pack,&v);
    CHECK(v.frame==f0 && g_app->page_index==p0 && g_app->page==AIR_APP_GAME,"ff release does not advance");
    key(BSP_BTN_UP,BSP_BTN_LONG);
    for(int i=0;i<2000 && g_app->page==AIR_APP_GAME;i++) air_app_tick(g_app,100);
    CHECK(g_app->page==AIR_APP_OP || g_app->page==AIR_APP_CHOICE,"ff stops at OP/choice (page=%d)",(int)g_app->page);
    if (g_app->page == AIR_APP_OP) {
        CHECK(!g_app->fast_forward && !g_app->auto_mode,"ff clears at OP");
        click(BSP_BTN_OK); // skip OP
        CHECK(g_app->page==AIR_APP_GAME,"skipping OP returns to game");
        key(BSP_BTN_UP,BSP_BTN_LONG);
        for(int i=0;i<2000 && g_app->page==AIR_APP_GAME;i++) air_app_tick(g_app,100);
    }
    CHECK(g_app->page==AIR_APP_CHOICE,"ff stops at choice (page=%d node=%s fast=%d)",(int)g_app->page,air_engine_node_id(&g_app->pack,&g_app->engine),(int)g_app->fast_forward);
    CHECK(!g_app->fast_forward && !g_app->auto_mode,"ff clears at choice");
    CHECK(g_app->list_sel==0,"ff never auto-selects choice");

    // choice cursor clamp + menu preserve selection/page
    click(BSP_BTN_UP); CHECK(g_app->list_sel==0,"choice up clamp");
    click(BSP_BTN_DOWN); CHECK(g_app->list_sel==1,"choice down");
    key(BSP_BTN_OK,BSP_BTN_LONG); CHECK(g_app->page==AIR_APP_MENU,"menu from choice");
    click(BSP_BTN_OK); CHECK(g_app->page==AIR_APP_CHOICE,"menu returns choice page");
    CHECK(g_app->list_sel==1,"menu return preserves choice cursor");
    // menu / history preserve text page
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK); click(BSP_BTN_OK);
    g_app->store.settings.large_font = 1; // 20px layout makes ~34-char lines wrap to 2 pages
    for (int tries = 0; tries < 40 && g_app->page == AIR_APP_GAME && g_app->page_count <= 1; ++tries) {
        g_app->typing = false;
        click(BSP_BTN_OK);
    }
    CHECK(g_app->page == AIR_APP_GAME && g_app->page_count > 1, "found multi-page line (page=%d pc=%d)", (int)g_app->page, g_app->page_count);
    if (g_app->page == AIR_APP_GAME && g_app->page_count > 1) {
        click(BSP_BTN_OK);
        CHECK(g_app->page_index == 1, "typing short press moves to page 2");
        key(BSP_BTN_OK,BSP_BTN_LONG); CHECK(g_app->page==AIR_APP_MENU,"menu from game");
        click(BSP_BTN_OK); CHECK(g_app->page==AIR_APP_GAME && g_app->page_index==1,"menu return preserves page index");
        key(BSP_BTN_OK,BSP_BTN_LONG); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK);
        CHECK(g_app->page==AIR_APP_HISTORY,"history page from menu");
        click(BSP_BTN_OK); CHECK(g_app->page==AIR_APP_GAME && g_app->page_index==1,"history return preserves page index");
    }

    // 30 save slots + auto slot UI and save/load
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK); click(BSP_BTN_OK);
    key(BSP_BTN_OK,BSP_BTN_LONG);
    click(BSP_BTN_DOWN); click(BSP_BTN_OK); // save slots
    CHECK(g_app->page==AIR_APP_SLOTS_SAVE,"save slots page");
    for(int i=0;i<29;i++) click(BSP_BTN_DOWN);
    CHECK(g_app->slot_sel==29,"30th slot selectable");
    reset_writes(); click(BSP_BTN_OK);
    CHECK(g_slot_ok[29],"slot 30 written");
    CHECK(g_app->page==AIR_APP_SLOTS_SAVE,"still slots after save");
    key(BSP_BTN_OK,BSP_BTN_LONG); CHECK(g_app->page==AIR_APP_MENU,"long OK returns menu from slots");
    click(BSP_BTN_DOWN); click(BSP_BTN_OK); // load slots
    CHECK(g_app->page==AIR_APP_SLOTS_LOAD,"load slots page");
    for(int i=0;i<31;i++) click(BSP_BTN_DOWN); // clamp at 30 (auto + 30)
    CHECK(g_app->slot_sel==30,"load list has auto + 30 slots");
    // load slot 30 (index 30)
    click(BSP_BTN_OK);
    CHECK(g_app->page==AIR_APP_GAME,"load slot 30 returns to game");
    // auto save flush & continue
    air_app_flush(g_app);
    CHECK(g_auto_ok,"flush writes auto slot");
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    reset_writes();
    click(BSP_BTN_DOWN); click(BSP_BTN_OK); // continue
    CHECK(g_app->page==AIR_APP_GAME,"continue loads auto slot");

    // settings dual font toggle
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK); // settings
    CHECK(g_app->page==AIR_APP_SETTINGS,"settings page");
    reset_writes();
    for(int i=0;i<4;i++) click(BSP_BTN_DOWN);
    click(BSP_BTN_OK);
    CHECK(g_app->store.settings.large_font==1,"large font toggled on (20px)");
    CHECK(g_settings_saves==1,"settings save on toggle");

    // CG gallery: locked initially; clear flag unlocks; gallery read-only
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK); // extras
    CHECK(g_app->page==AIR_APP_EXTRAS,"extras page");
    reset_writes();
    click(BSP_BTN_OK); // gallery
    CHECK(g_app->page==AIR_APP_GALLERY,"gallery page");
    click(BSP_BTN_OK);
    CHECK(g_app->page==AIR_APP_GALLERY,"locked gallery group does not open");
    CHECK(strstr(g_notice,"未解锁")!=NULL,"locked gallery notice");
    const int f_ayu = air_flag_find(&g_app->pack,"ayuClear");
    CHECK(f_ayu>=0,"ayuClear flag exists");
    g_app->store.progress.globals[f_ayu]=1;
    // re-render gallery list via a navigation click then open
    click(BSP_BTN_DOWN); click(BSP_BTN_UP); click(BSP_BTN_OK);
    CHECK(g_app->page==AIR_APP_GALLERY_CG,"unlocked gallery opens CG");
    CHECK(g_progress_saves==0 && g_auto_writes==0 && !cg_any_viewed(g_app),"gallery view writes/unlocks nothing");
    click(BSP_BTN_OK); CHECK(g_app->page==AIR_APP_GALLERY,"gallery CG returns to list");

    // CG recall: image-only entry opens isolated gallery view; story entry previews engine frame
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK); // extras
    reset_writes();
    click(BSP_BTN_DOWN); click(BSP_BTN_OK); // recall
    CHECK(g_app->page==AIR_APP_RECALL,"recall page");
    int img_only_idx=-1, story_idx=-1;
    for (unsigned i=0;i<g_app->pack.meta.memory_count;i++) {
        const air_memory_t *m=air_memory(&g_app->pack,(uint16_t)i);
        if (!m) continue;
        if (m->node==AIR_NONE16 && img_only_idx<0) img_only_idx=(int)i;
        if (m->node!=AIR_NONE16 && story_idx<0) story_idx=(int)i;
    }
    CHECK(img_only_idx>=0 && story_idx>=0,"recall has story and image-only entries");
    // choose image-only entry
    for(int i=0;i<img_only_idx;i++) click(BSP_BTN_DOWN);
    CHECK(g_app->recall_sel==img_only_idx,"navigated to image-only recall entry");
    click(BSP_BTN_OK);
    CHECK(g_app->page==AIR_APP_GALLERY_CG,"image-only recall shows CG");
    CHECK(g_progress_saves==0 && g_auto_writes==0 && !cg_any_viewed(g_app),"image recall isolated");
    click(BSP_BTN_OK); CHECK(g_app->page==AIR_APP_RECALL,"image recall returns to recall");
    // choose story entry
    g_app->recall_sel=story_idx;
    // trigger re-render with a down/up click to clamp? directly click OK uses recall_sel
    click(BSP_BTN_OK);
    CHECK(g_app->page==AIR_APP_GAME && g_app->game_mode==AIR_GAME_CHAPTER && g_app->engine.chapter_mode,"story recall enters trial engine");
    {
        const air_memory_t *m=air_memory(&g_app->pack,(uint16_t)story_idx);
        CHECK(m && g_app->engine.node==m->node && g_app->engine.frame==m->frame,"story recall starts at recorded node/frame");
    }
    key(BSP_BTN_UP,BSP_BTN_LONG);
    for(int i=0;i<60 && g_app->page==AIR_APP_GAME;i++) air_app_tick(g_app,100);
    key(BSP_BTN_UP,BSP_BTN_RELEASE);
    CHECK(g_progress_saves==0 && g_auto_writes==0 && !cg_any_viewed(g_app),"story recall writes nothing");
    CHECK(g_app->page==AIR_APP_GAME || g_app->page==AIR_APP_CHOICE || g_app->page==AIR_APP_ENDING || g_app->page==AIR_APP_OP,"recall stays in reading flow");

    // chapter/1B preview isolation from formal progress: first test 1B extras entry
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK); // directory
    CHECK(g_app->page==AIR_APP_DIRECTORY,"directory page");
    for(int i=0;i<7;i++) click(BSP_BTN_DOWN);
    click(BSP_BTN_OK); CHECK(g_app->page==AIR_APP_CHAPTERS,"extras route chapters");
    CHECK(g_app->chapter_route==7,"extras route index 7");
    reset_writes();
    click(BSP_BTN_OK); CHECK(g_app->page==AIR_APP_TRANSITION,"open transition page");
    click(BSP_BTN_OK);
    CHECK(g_app->page==AIR_APP_GAME && g_app->game_mode==AIR_GAME_CHAPTER,"1B extras preview enters game");
    CHECK(strcmp(air_engine_node_id(&g_app->pack,&g_app->engine),"seen120_156474")==0,"1B preview starts at seen120_156474");
    key(BSP_BTN_UP,BSP_BTN_LONG);
    for(int i=0;i<200 && g_app->page==AIR_APP_GAME;i++) air_app_tick(g_app,100);
    key(BSP_BTN_UP,BSP_BTN_RELEASE);
    CHECK(g_app->page==AIR_APP_ENDING,"1B preview stops after its 33 frames (page=%d)",(int)g_app->page);
    CHECK(g_progress_saves==0 && g_auto_writes==0 && g_settings_saves==0,"1B preview writes nothing");
    CHECK(g_app->store.progress.ending_mask==0 && !cg_any_viewed(g_app),"1B preview unlocks nothing");
    click(BSP_BTN_OK);
    CHECK(g_app->page==AIR_APP_CHAPTERS,"1B preview returns to chapter list");

    // formal chapter preview (shiori last chapter, linear-ish) reaches ending without writes/unlocks
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK); // directory
    for(int i=0;i<6;i++) click(BSP_BTN_DOWN); // shiori route
    click(BSP_BTN_OK);
    CHECK(g_app->chapter_route==6,"shiori route index 6");
    const air_route_t *sr=air_route(&g_app->pack,6);
    CHECK(sr && sr->count==3,"shiori route has 3 chapters");
    click(BSP_BTN_DOWN); click(BSP_BTN_DOWN);
    reset_writes();
    click(BSP_BTN_OK); click(BSP_BTN_OK); // transition -> enter preview
    CHECK(g_app->page==AIR_APP_GAME && g_app->game_mode==AIR_GAME_CHAPTER,"chapter preview enters game");
    key(BSP_BTN_UP,BSP_BTN_LONG);
    for(int i=0;i<120000 && g_app->page!=AIR_APP_ENDING;i++){
        if(g_app->page==AIR_APP_GAME){ air_app_tick(g_app,100); if(g_app->page==AIR_APP_GAME && !g_app->fast_forward) key(BSP_BTN_UP,BSP_BTN_LONG); }
        else if(g_app->page==AIR_APP_CHOICE){ click(BSP_BTN_OK); if(g_app->page==AIR_APP_GAME) key(BSP_BTN_UP,BSP_BTN_LONG); }
        else if(g_app->page==AIR_APP_OP){ click(BSP_BTN_OK); }
        else if(g_app->page==AIR_APP_ERROR){ CHECK(false,"chapter preview engine error"); break; }
    }
    CHECK(g_app->page==AIR_APP_ENDING,"chapter preview reaches ending page");
    CHECK(g_progress_saves==0 && g_auto_writes==0 && g_settings_saves==0,"chapter preview writes no NVS");
    CHECK(g_app->store.progress.ending_mask==0 && !cg_any_viewed(g_app),"chapter preview unlocks no ending/CG");
    click(BSP_BTN_OK);
    CHECK(g_app->page==AIR_APP_CHAPTERS,"chapter preview ending returns to chapter list");

    // music appreciation
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK);
    click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK); // music
    CHECK(g_app->page==AIR_APP_MUSIC,"music page");
    reset_writes();
    click(BSP_BTN_OK);
    CHECK(g_audio_playing && g_audio_kind==0 && g_audio_loop,"music plays title track looping");
    click(BSP_BTN_OK); CHECK(!g_audio_playing,"music OK stops");
    click(BSP_BTN_DOWN); click(BSP_BTN_OK);
    CHECK(g_audio_playing && g_audio_kind==1,"music plays OP track");
    key(BSP_BTN_OK,BSP_BTN_LONG);
    CHECK(g_app->page==AIR_APP_EXTRAS,"music long OK returns extras");
    CHECK(g_audio_playing && g_audio_kind==0,"extras restores title bgm");
    CHECK(g_progress_saves==0 && g_auto_writes==0,"music/list writes no progress");

    // Formal normal playthrough of the ayu_bad witness: endings/CG only unlock in normal mode.
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK); reset_writes();
    click(BSP_BTN_OK); // start -> title -> new game
    {
        const kw_plan_t *plan=&KW_PLANS[0];
        unsigned pi=0; int ticks=0;
        g_app->typing=false;
        key(BSP_BTN_UP,BSP_BTN_LONG);
        for(; ticks<400000 && g_app->page!=AIR_APP_ENDING; ticks++){
            if(g_app->page==AIR_APP_GAME){
                if(!g_app->fast_forward) key(BSP_BTN_UP,BSP_BTN_LONG);
                air_app_tick(g_app,100);
            } else if(g_app->page==AIR_APP_CHOICE){
                if(pi>=plan->pick_count){ CHECK(false,"normal witness choices exhausted pi=%u",pi); break; }
                const char *nid=air_engine_node_id(&g_app->pack,&g_app->engine);
                CHECK(strcmp(nid,plan->picks[pi].node)==0,"normal witness node got=%s want=%s pi=%u",nid,plan->picks[pi].node,pi);
                while(g_app->list_sel<plan->picks[pi].visible) click(BSP_BTN_DOWN);
                while(g_app->list_sel>plan->picks[pi].visible) click(BSP_BTN_UP);
                click(BSP_BTN_OK); pi++;
                if(g_app->page==AIR_APP_GAME) key(BSP_BTN_UP,BSP_BTN_LONG);
            } else if(g_app->page==AIR_APP_OP){
                click(BSP_BTN_OK);
                if(g_app->page==AIR_APP_GAME) key(BSP_BTN_UP,BSP_BTN_LONG);
            } else if(g_app->page==AIR_APP_ERROR){ CHECK(false,"normal witness engine error"); break; }
            else { CHECK(false,"normal witness unexpected page %d",(int)g_app->page); break; }
        }
        CHECK(g_app->page==AIR_APP_ENDING,"normal witness reaches ending (ticks=%d pi=%u)",ticks,pi);
        CHECK(pi==plan->pick_count,"normal witness consumed all picks");
        CHECK(strcmp(g_ending_title,"亚由线 · 坏结局")==0,"normal ending title matches (got %s)",g_ending_title);
        int eidx=-1;
        for(unsigned i=0;i<g_app->pack.meta.ending_count;i++){
            const air_ending_t *e=air_ending(&g_app->pack,(uint16_t)i); char t[96]="";
            if(e) air_text_z(&g_app->pack,e->title_off,t,sizeof(t));
            if(strcmp(t,g_ending_title)==0){ eidx=(int)i; break; }
        }
        CHECK(eidx>=0 && (g_app->store.progress.ending_mask & (1u<<eidx)),"normal ending unlocked in progress mask (idx=%d mask=0x%x)",eidx,(unsigned)g_app->store.progress.ending_mask);
        CHECK(g_progress_saves>0 && g_auto_writes>0,"normal play saves progress and auto slot");
        CHECK(cg_any_viewed(g_app),"normal play marks viewed CG groups");
        click(BSP_BTN_OK);
        CHECK(g_app->page==AIR_APP_TITLE,"normal ending returns to title");
        printf("NORMAL_PLAY ending=ayu_bad pi=%u ticks=%d progress_saves=%d auto_writes=%d\n",pi,ticks,g_progress_saves,g_auto_writes);
    }

    if(g_fails){ fprintf(stderr,"FAILURES %d\n",g_fails); free(b); free(g_app); return 1; }
    printf("KANON_APP_TESTS_OK\n"); free(b); free(g_app); return 0;
}
