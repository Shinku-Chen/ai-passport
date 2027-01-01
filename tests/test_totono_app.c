// tests/test_totono_app.c -- Host test of TOTONO reader key semantics & preview isolation.
#define AIR_PROGRESS_MAGIC 0x54545052u
#include "air_app.h"
#include "air_audio.h"
#include "air_image.h"
#include "air_op_dma.h"
#include "air_store.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const lv_font_t air_cjk_16;
static air_app_t *g_app;
static int g_fails;
static int g_progress_saves, g_auto_writes, g_settings_saves;
static int g_audio_kind = -1; static bool g_audio_playing;
static char g_notice[96];
static char g_title_progress[64];
static int g_rows_count;
static char g_rows_text[AIR_UI_ROWS][96];
static char g_ending_title[96];

static void copy_str(char *d, size_t c, const char *s){ if(!d||!c)return; if(!s){d[0]=0;return;} size_t n=strlen(s); if(n>=c)n=c-1; memcpy(d,s,n); d[n]=0; }
static void capture_rows(const air_ui_row_t *rows, int count){
    g_rows_count=count; if(count>AIR_UI_ROWS)count=AIR_UI_ROWS;
    for(int i=0;i<AIR_UI_ROWS;i++) g_rows_text[i][0]=0;
    if(!rows)return;
    for(int i=0;i<count;i++) copy_str(g_rows_text[i],sizeof(g_rows_text[i]),rows[i].text);
}
/* UI stubs */
bool air_ui_create(air_ui_t *ui, uint16_t *pixels, const lv_font_t *font){ (void)font; if(!ui)return false; memset(ui,0,sizeof(*ui)); ui->canvas.pixels=pixels; ui->canvas.canvas_h=AIR_CANVAS_H; return true; }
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
const char *air_store_pkg_prefix(void){ return "t"; }
/* audio/image/bsp stubs */
bool air_audio_init(void){ return true; }
void air_audio_play(const air_pack_t *p,uint8_t kind,bool loop,uint8_t vol){ (void)p;(void)loop;(void)vol; g_audio_kind=kind; g_audio_playing=true; }
void air_audio_stop(void){ g_audio_playing=false; }
bool air_audio_playing(void){ return g_audio_playing; }
void air_audio_set_volume(uint8_t v){ (void)v; }
void air_image_clear(air_canvas_t *i){ (void)i; }
bool air_image_scene(air_canvas_t *i,const air_pack_t *p,uint16_t pic){ (void)i;(void)p;(void)pic; return true; }
bool air_image_stage(air_canvas_t *i,const air_pack_t *p,uint16_t img){ (void)i;(void)p;(void)img; return true; }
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
static unsigned char *load(const char *p,size_t *n){ FILE*f=fopen(p,"rb"); if(!f)return NULL; fseek(f,0,SEEK_END); *n=ftell(f); fseek(f,0,SEEK_SET); unsigned char*b=malloc(*n); fread(b,1,*n,f); fclose(f); return b; }
#define CHECK(c,...) do{ if(!(c)){ fprintf(stderr,"FAIL: "); fprintf(stderr,__VA_ARGS__); fprintf(stderr,"\n"); g_fails++; } }while(0)

int main(int argc,char**argv){
    if(argc<2){fprintf(stderr,"usage: %s pack\n",argv[0]);return 2;}
    size_t n=0; unsigned char*b=load(argv[1],&n); if(!b)return 2;
    g_app=calloc(1,sizeof(*g_app));
    CHECK(air_app_init(g_app,b,(uint32_t)n),"init");
    CHECK(g_app->page==AIR_APP_TITLE,"title page");
    CHECK(g_audio_playing && g_audio_kind==AIR_AUDIO_TITLE,"title bgm starts");
    CHECK(g_app->pack.meta.node_count==632,"pack nodes");
    // start new game
    click(BSP_BTN_OK);
    CHECK(g_app->page==AIR_APP_GAME,"new game enters game");
    CHECK(g_audio_playing==false,"game stops title bgm");
    // short press during typing must advance immediately, not just finish typing
    air_engine_view_t v; air_engine_view(&g_app->engine,&g_app->pack,&v);
    uint16_t f0=v.frame;
    g_app->typing=true; // force typing state
    click(BSP_BTN_OK);
    air_engine_view(&g_app->engine,&g_app->pack,&v);
    CHECK(g_app->page==AIR_APP_CHOICE || v.frame!=f0 || g_app->page_index>0,"typing short press advances");
    // reset fresh to test keys more deterministically
    g_app->game_mode=AIR_GAME_NORMAL; g_progress_saves=0; g_auto_writes=0;
    click(BSP_BTN_OK); // title? no, in game; just reinit app fresh
    air_app_init(g_app,b,(uint32_t)n);
    click(BSP_BTN_OK); // new game
    // double click treated as click
    air_engine_view(&g_app->engine,&g_app->pack,&v); f0=v.frame; g_app->typing=false;
    key(BSP_BTN_OK,BSP_BTN_DOUBLE);
    air_engine_view(&g_app->engine,&g_app->pack,&v);
    CHECK(g_app->page==AIR_APP_CHOICE || v.frame!=f0 || g_app->page_index>0,"double-click advances");
    // long DOWN toggles auto; short DOWN exits auto and advances in same press
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    g_app->typing=false; air_engine_view(&g_app->engine,&g_app->pack,&v); f0=v.frame; uint16_t p0=(uint16_t)g_app->page_index;
    key(BSP_BTN_DOWN,BSP_BTN_LONG); CHECK(g_app->auto_mode,"long down enables auto");
    click(BSP_BTN_DOWN);
    CHECK(!g_app->auto_mode,"short key exits auto");
    air_engine_view(&g_app->engine,&g_app->pack,&v);
    CHECK(g_app->page==AIR_APP_CHOICE || v.frame!=f0 || g_app->page_index!=p0,"auto exit advances same key");
    // long UP fast forward stops at choice and release does not advance
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    g_app->typing=false; air_engine_view(&g_app->engine,&g_app->pack,&v); f0=v.frame;
    key(BSP_BTN_UP,BSP_BTN_LONG); CHECK(g_app->fast_forward,"long up ff on");
    key(BSP_BTN_UP,BSP_BTN_RELEASE); CHECK(!g_app->fast_forward,"release stops ff");
    air_engine_view(&g_app->engine,&g_app->pack,&v); CHECK(v.frame==f0 && g_app->page==AIR_APP_GAME,"release does not advance");
    key(BSP_BTN_UP,BSP_BTN_LONG);
    for(int i=0;i<200 && g_app->page==AIR_APP_GAME;i++) air_app_tick(g_app,100);
    CHECK(g_app->page==AIR_APP_CHOICE,"ff stops at choice");
    CHECK(!g_app->fast_forward,"ff cleared at choice");
    // choice cursor clamp + menu return preserves choice list/cursor
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    for(int i=0;i<200 && g_app->page==AIR_APP_GAME;i++) { g_app->typing=false; air_app_tick(g_app, 10000); if(g_app->fast_forward) break; /* advance manually */ key(BSP_BTN_OK,BSP_BTN_DOUBLE); }
    // instead robustly navigate: use fastforward long UP ticks
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    key(BSP_BTN_UP,BSP_BTN_LONG);
    for(int i=0;i<300 && g_app->page==AIR_APP_GAME;i++) air_app_tick(g_app,100);
    key(BSP_BTN_UP,BSP_BTN_RELEASE);
    CHECK(g_app->page==AIR_APP_CHOICE,"reached choice for cursor test");
    CHECK(g_app->list_sel==0,"choice initial sel 0");
    click(BSP_BTN_UP); CHECK(g_app->list_sel==0,"choice up clamp");
    click(BSP_BTN_DOWN); CHECK(g_app->list_sel==1,"choice down");
    key(BSP_BTN_OK,BSP_BTN_LONG); CHECK(g_app->page==AIR_APP_MENU,"menu from choice");
    // menu action continue reading (row0)
    click(BSP_BTN_OK); CHECK(g_app->page==AIR_APP_CHOICE,"menu returns choice page");
    CHECK(g_app->list_sel==1,"menu return preserves cursor");
    // menu/history return preserves the same text page
    air_app_init(g_app,b,(uint32_t)n); click(BSP_BTN_OK);
    if (g_app->page == AIR_APP_GAME && g_app->page_count > 1) {
        click(BSP_BTN_OK); // typing short press advances to page 2
        CHECK(g_app->page_index == 1, "typing short press advances to next page");
        key(BSP_BTN_OK,BSP_BTN_LONG); CHECK(g_app->page == AIR_APP_MENU, "menu from game");
        click(BSP_BTN_OK); CHECK(g_app->page == AIR_APP_GAME && g_app->page_index == 1, "menu return preserves page index");
        key(BSP_BTN_OK,BSP_BTN_LONG); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK); // history
        CHECK(g_app->page == AIR_APP_HISTORY, "history page from menu");
        click(BSP_BTN_OK); CHECK(g_app->page == AIR_APP_GAME && g_app->page_index == 1, "history return preserves page index");
    }
    // chapter preview isolation: navigate title->chapters->main route->f1112b->ending
    air_app_init(g_app,b,(uint32_t)n);
    g_progress_saves=0; g_auto_writes=0; g_settings_saves=0;
    click(BSP_BTN_DOWN); click(BSP_BTN_DOWN); click(BSP_BTN_OK); // chapters directory
    CHECK(g_app->page==AIR_APP_DIRECTORY,"directory page");
    click(BSP_BTN_OK); CHECK(g_app->page==AIR_APP_CHAPTERS,"chapters page");
    for(int i=0;i<10;i++) click(BSP_BTN_DOWN);
    click(BSP_BTN_OK); // f1112b chapter preview
    CHECK(g_app->page==AIR_APP_GAME && g_app->game_mode==AIR_GAME_CHAPTER,"chapter preview game");
    CHECK(g_app->engine.chapter_mode==1,"engine chapter_mode");
    key(BSP_BTN_UP,BSP_BTN_LONG);
    for(int i=0;i<400 && g_app->page==AIR_APP_GAME;i++) air_app_tick(g_app,100);
    key(BSP_BTN_UP,BSP_BTN_RELEASE);
    CHECK(g_app->page==AIR_APP_ENDING,"chapter preview reaches ending page");
    CHECK(g_progress_saves==0,"chapter preview writes no progress");
    CHECK(g_auto_writes==0,"chapter preview writes no auto save");
    CHECK(g_app->store.progress.ending_mask==0,"chapter preview unlocks no ending");
    CHECK(g_settings_saves==0,"chapter preview writes no settings");

    if(g_fails){ fprintf(stderr,"FAILURES %d\n",g_fails); return 1; }
    printf("TOTONO_APP_TESTS_OK\n"); free(b); free(g_app); return 0;
}
