#include "aoitori_audio.h"
#include "opus.h"
#include "bsp_audio.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <stdatomic.h>
#define CHECK(c) do { if (!(c)) {fprintf(stderr,"FAIL %d: %s\n",__LINE__,#c); exit(1);} } while(0)
static aoi_pack_t pk;
static atomic_uint writes, samples, init_count, volume, heap_creates;
static atomic_int pace_ms, block_ms, sink_fail, format_fail, init_fail, in_write;
static atomic_int init_hook, hook_entered, hook_release, stop_result;
static unsigned task_stack, task_priority;
static struct { pthread_t thread; void (*fn)(void *); void *arg; } tasks[32];
static unsigned task_count;
int64_t esp_timer_get_time(void)
{ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return (int64_t)ts.tv_sec*1000000+ts.tv_nsec/1000; }
void vTaskDelay(TickType_t ticks) { usleep((unsigned)ticks*1000); }
void vTaskDelete(TaskHandle_t t) { (void)t; pthread_exit(NULL); }
static void *launch(void *p) { unsigned i=(unsigned)(uintptr_t)p; tasks[i].fn(tasks[i].arg); return NULL; }
BaseType_t xTaskCreate(void (*fn)(void *),const char *name,uint32_t stack,void *arg,unsigned priority,TaskHandle_t *out)
{
    (void)name; CHECK(task_count<32); unsigned i=task_count++;
    task_stack=stack; task_priority=priority; tasks[i].fn=fn; tasks[i].arg=arg;
    *out=&tasks[i]; return pthread_create(&tasks[i].thread,NULL,launch,(void *)(uintptr_t)i)==0?pdPASS:0;
}
esp_err_t bsp_audio_init(void) { atomic_fetch_add(&init_count,1); return init_fail?ESP_FAIL:ESP_OK; }
void bsp_audio_set_volume(uint8_t v) { volume=v; }
esp_err_t bsp_audio_set_format(uint32_t hz,uint8_t bits,uint8_t ch)
{ CHECK(init_count&&volume==65&&hz==48000&&bits==16&&ch==1); return format_fail?ESP_FAIL:ESP_OK; }
esp_err_t bsp_audio_write(const void *data,size_t bytes)
{
    CHECK(data&&volume==65&&init_count); in_write=1;
    if (block_ms) usleep((unsigned)block_ms*1000);
    if (sink_fail) return ESP_FAIL;
    atomic_fetch_add(&samples,(unsigned)bytes/2); atomic_fetch_add(&writes,1);
    if (pace_ms) usleep((unsigned)pace_ms*1000);
    return ESP_OK;
}
int __real_opus_decoder_init(OpusDecoder *,opus_int32,int);
int __wrap_opus_decoder_init(OpusDecoder *d,opus_int32 fs,int channels)
{
    if(init_hook) { hook_entered=1; while(!hook_release) usleep(1000); }
    return __real_opus_decoder_init(d,fs,channels);
}
OpusDecoder *__real_opus_decoder_create(opus_int32,int,int *);
OpusDecoder *__wrap_opus_decoder_create(opus_int32 rate,int channels,int *err)
{ ++heap_creates; return __real_opus_decoder_create(rate,channels,err); }
static bool await_writes(unsigned base,unsigned delta,unsigned timeout)
{
    for(unsigned ms=0;ms<timeout;ms++) { if(writes-base>=delta) return true; usleep(1000); }
    return false;
}
static void shutdown_worker(void)
{
    CHECK(aoi_audio_shutdown());
    CHECK(pk.scratch_owner==0);
    pthread_join(tasks[task_count-1].thread,NULL);
}
static void reset_sink(void)
{ writes=0; samples=0; block_ms=0; pace_ms=0; sink_fail=0; format_fail=0; init_fail=0; in_write=0; }
static void *stop_thread(void *unused)
{ (void)unused; stop_result=aoi_audio_stop()?1:0; return NULL; }
int main(int argc,char **argv)
{
    CHECK(argc==2); FILE *f=fopen(argv[1],"rb"); CHECK(f); fseek(f,0,SEEK_END); long n=ftell(f); rewind(f);
    uint8_t *blob=malloc((size_t)n); CHECK(blob&&fread(blob,1,(size_t)n,f)==(size_t)n); fclose(f);
    char err[96]; CHECK(aoi_pack_load(&pk,blob,(uint32_t)n,err,sizeof(err)));
    reset_sink(); CHECK(aoi_audio_init(&pk)); CHECK(task_stack==12288&&task_priority==6);
    // Request before the hardware init finishes is retained (the startup order).
    pace_ms=1; CHECK(aoi_audio_play(0,true)); CHECK(await_writes(0,4,3000));
    CHECK(pk.scratch_owner==AOI_SCRATCH_AUDIO&&heap_creates==0);
    char speaker[64],body[512]; CHECK(!aoi_pack_text(&pk,0,speaker,sizeof(speaker),body,sizeof(body)));
    CHECK(aoi_audio_stop()&&!aoi_audio_fault()&&pk.scratch_owner==0);
    CHECK(aoi_pack_text(&pk,0,speaker,sizeof(speaker),body,sizeof(body))&&body[0]);
    unsigned before=writes;
    CHECK(aoi_audio_play(0,true)); CHECK(await_writes(before,3,2000));
    CHECK(aoi_audio_play(1,true));
    for(int i=0;i<2000&&aoi_audio_track()!=1;i++) usleep(1000);
    CHECK(aoi_audio_track()==1&&!aoi_audio_fault());
    CHECK(aoi_audio_stop()&&!aoi_audio_fault());
    CHECK(aoi_audio_play(2,false)); CHECK(await_writes(writes,3,2000));
    CHECK(aoi_audio_stop()&&!aoi_audio_fault());
    shutdown_worker();
    // Full production decode: exact pre_skip and tail sample counts, all tracks.
    for(unsigned track=0;track<3;track++) {
        reset_sink(); CHECK(aoi_audio_init(&pk)); CHECK(aoi_audio_play((int)track,false));
        CHECK(await_writes(0,1,3000));
        for(int i=0;i<30000;i++) {
            if(!aoi_audio_playing()&&aoi_audio_track()==AOI_AUDIO_NONE) break;
            usleep(1000);
        }
        CHECK(!aoi_audio_fault()&&!aoi_audio_playing());
        CHECK(samples==pk.audio[track].samples&&pk.scratch_owner==0);
        printf("AUDIO track%u samples=%u expected=%u\n",track,(unsigned)samples,pk.audio[track].samples);
        shutdown_worker();
    }
    // Stop while decoder init is in flight cannot acknowledge an occupied arena.
    reset_sink(); init_hook=1; hook_entered=0; hook_release=0; stop_result=-1;
    CHECK(aoi_audio_init(&pk)); CHECK(aoi_audio_play(0,true));
    for(int i=0;i<2000&&!hook_entered;i++) usleep(1000);
    CHECK(hook_entered);
    pthread_t stopper; CHECK(!pthread_create(&stopper,NULL,stop_thread,NULL));
    usleep(30000); CHECK(stop_result==-1&&pk.scratch_owner==AOI_SCRATCH_AUDIO);
    hook_release=1; pthread_join(stopper,NULL); CHECK(stop_result==1&&pk.scratch_owner==0&&writes==0);
    init_hook=0; shutdown_worker();
    // Pending claim behind a reader: stop cancels before any decoder can start.
    reset_sink(); CHECK(aoi_audio_init(&pk));
    CHECK(aoi_pack_scratch_acquire(&pk,AOI_SCRATCH_READER,8192)); CHECK(aoi_audio_play(0,true));
    usleep(30000); CHECK(writes==0); CHECK(aoi_audio_stop());
    aoi_pack_scratch_release(&pk,AOI_SCRATCH_READER); usleep(30000); CHECK(writes==0&&!aoi_audio_fault());
    shutdown_worker();
    // Real sink/format errors are faults; cancellation above was not.
    for(int kind=0;kind<2;kind++) {
        reset_sink(); sink_fail=kind==0; format_fail=kind==1;
        CHECK(aoi_audio_init(&pk)); CHECK(aoi_audio_play(0,false));
        for(int i=0;i<2000&&!aoi_audio_fault();i++) usleep(1000);
        CHECK(aoi_audio_fault()); CHECK(aoi_audio_stop()&&pk.scratch_owner==0);
        shutdown_worker();
    }
    reset_sink(); block_ms=1500; CHECK(aoi_audio_init(&pk)); CHECK(aoi_audio_play(0,false));
    for(int i=0;i<2000&&!in_write;i++) usleep(1000);
    CHECK(in_write);
    CHECK(!aoi_audio_stop()&&aoi_audio_fault()&&pk.scratch_owner==AOI_SCRATCH_AUDIO);
    CHECK(!aoi_pack_text(&pk,0,speaker,sizeof(speaker),body,sizeof(body)));
    usleep(1600000); CHECK(aoi_audio_stop()&&pk.scratch_owner==0); shutdown_worker();
    CHECK(heap_creates==0);
    puts("AUDIO production worker stop/switch/replay/full/init-inflight/claim/timeout/fault PASS");
    free(blob); return 0;
}
