#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../main/air/air_audio.c"

static uint8_t last_volume;

esp_err_t bsp_audio_init(void)
{
    return ESP_OK;
}

esp_err_t bsp_audio_set_format(uint32_t hz, uint8_t bits, uint8_t ch)
{
    (void)hz;
    (void)bits;
    (void)ch;
    return ESP_OK;
}

esp_err_t bsp_audio_write(const void *pcm, size_t bytes)
{
    (void)pcm;
    (void)bytes;
    return ESP_OK;
}

void bsp_audio_set_volume(uint8_t percent)
{
    last_volume = percent;
}

static void expect(bool cond, const char *what)
{
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", what);
        exit(1);
    }
}

int main(void)
{
    air_pack_t pack;
    memset(&pack, 0, sizeof(pack));
    pack.meta.audio_count = 2;

    air_audio_host_reset();
    air_audio_host_state_t st = air_audio_host_state();
    expect(!st.playing && st.generation == 0, "idle");

    air_audio_play(&pack, AIR_AUDIO_TITLE, true, 70);
    st = air_audio_host_state();
    expect(st.playing && st.kind == AIR_AUDIO_TITLE && st.loop && st.volume == 70 &&
           st.generation == 1, "title start");
    const uint32_t title_gen = st.generation;
    expect(air_audio_host_generation_valid(title_gen), "title generation valid");
    expect(air_audio_playing(), "title playing");

    air_audio_play(&pack, AIR_AUDIO_OP, false, 55);
    st = air_audio_host_state();
    expect(st.playing && st.kind == AIR_AUDIO_OP && !st.loop && st.volume == 55 &&
           st.generation == 2, "switch to OP");
    expect(!air_audio_host_generation_valid(title_gen), "title generation invalid after switch");
    expect(air_audio_host_generation_valid(st.generation), "OP generation valid");

    air_audio_stop();
    st = air_audio_host_state();
    expect(!st.playing && !st.loop && st.generation == 3, "stop");
    expect(!air_audio_host_generation_valid(2), "OP generation invalid after stop");
    expect(!air_audio_playing(), "stopped");

    air_audio_play(&pack, AIR_AUDIO_TITLE, true, 80);
    st = air_audio_host_state();
    expect(st.playing && st.kind == AIR_AUDIO_TITLE && st.loop && st.volume == 80 &&
           st.generation == 4, "resume title");
    expect(air_audio_host_generation_valid(4), "resume generation valid");

    air_audio_set_volume(120);
    expect(last_volume == 100, "volume clamp");

    air_audio_host_reset();
    st = air_audio_host_state();
    expect(!st.playing && st.generation == 0, "reset");

    puts("air audio switch/stop/resume: PASS");
    return 0;
}
