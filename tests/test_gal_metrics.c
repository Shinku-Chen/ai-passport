// tests/test_gal_metrics.c —— 指标所有权：LVGL 只允许 GUI owner 触碰。
//
// 生产 gal_metrics.c 在这个桩里跑：主线程 gal_metrics_gui_update() 允许调用
// lv_mem_monitor；随后工作线程调用 note_phase（模拟音乐任务）与 fault，
// 断言 LVGL 监控函数一次都没有被工作线程调用。
#include "gal_metrics.h"
#include "lvgl.h"

#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

static int failures;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL: %s (%d)\n", m, __LINE__); failures++; } } while (0)

static void *audio_thread(void *arg)
{
    (void)arg;
    gal_metrics_note_phase("music-start title (opus live)");
    gal_metrics_note_opus_decode(1200);
    gal_metrics_note_fault("simulated audio fault");
    gal_metrics_note_phase("music-stop (decoder released)");
    return NULL;
}

int main(void)
{
    gal_metrics_init(NULL, NULL);

    // 还没有快照时，音频线程打印不能碰 LVGL。
    pthread_t th;
    pthread_create(&th, NULL, audio_thread, NULL);
    pthread_join(th, NULL);
    CHECK(lvmon_call_count() == 0, "no LVGL read before the GUI snapshot");

    // GUI owner 更新快照：唯一允许调用 lv_mem_monitor 的地方。
    gal_metrics_gui_update();
    CHECK(lvmon_call_count() == 1, "GUI owner updates the snapshot once");
    void *gui_thread = (void *)pthread_self();
    CHECK(lvmon_last_thread() == gui_thread, "snapshot taken on the GUI thread");

    // 音频线程再打印：只读快照，绝不调用 LVGL。
    pthread_create(&th, NULL, audio_thread, NULL);
    pthread_join(th, NULL);
    CHECK(lvmon_call_count() == 1, "audio thread never touches LVGL");
    CHECK(gal_metrics_fault_count() == 2, "faults are counted, not a sticky bool");

    if (failures) {
        printf("test_gal_metrics: %d failure(s)\n", failures);
    } else {
        printf("test_gal_metrics: PASS\n");
    }
    return failures ? 1 : 0;
}
