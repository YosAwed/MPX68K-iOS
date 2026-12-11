/* Host-side unit tests for dswin.c's ring-buffer backlog cap and crossfade. */
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "common.h"
#include "prop.h"
#include "dswin.h"
#include "adpcm.h"
#include "fmg_wrap.h"

Win68Conf Config;

static int failures = 0;

#define CHECK(cond, name) do { \
    if (cond) { \
        printf("PASS: %s\n", name); \
    } else { \
        printf("FAIL: %s (%s:%d)\n", name, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

/* ---- deterministic stubs for ADPCM and OPM ---- */
static short g_opm_level = 0;
static int g_opm_phase = 0;
static int g_adpcm_no_dma_calls = 0;

/* Optional pause hook inside OPM_Update to test lock contention deterministically. */
static pthread_mutex_t g_hook_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_hook_cv = PTHREAD_COND_INITIALIZER;
static int g_hook_arm = 0;
static int g_hook_entered = 0;
static int g_hook_release = 0;

void FASTCALL ADPCM_Update(signed short *buffer, DWORD length, int rate, BYTE *pbsp, BYTE *pbep)
{
    (void)buffer; (void)length; (void)rate; (void)pbsp; (void)pbep;
}
void ADPCM_SetVolume(BYTE vol) { (void)vol; }
void ADPCM_SetLimitBacklog(int enable) { (void)enable; }
void ADPCM_SetNoDmaPull(int enable) { if (enable) g_adpcm_no_dma_calls++; }

void OPM_Update(short *buffer, int length, int rate, BYTE *pbsp, BYTE *pbep)
{
    (void)rate; (void)pbsp; (void)pbep;
    pthread_mutex_lock(&g_hook_mu);
    if (g_hook_arm) {
        g_hook_arm = 0;
        g_hook_entered = 1;
        pthread_cond_broadcast(&g_hook_cv);
        while (!g_hook_release) {
            pthread_cond_wait(&g_hook_cv, &g_hook_mu);
        }
    }
    pthread_mutex_unlock(&g_hook_mu);
    for (int i = 0; i < length; i++) {
        /* Alternating +/- polarity across calls avoids DC-blocker attenuation. */
        short s = (g_opm_phase++ & 1) ? g_opm_level : (short)-g_opm_level;
        buffer[i * 2]     = s;
        buffer[i * 2 + 1] = s;
    }
}
void OPM_SetVolume(BYTE vol) { (void)vol; }

extern void X68000_AudioCallBack(void *buffer, const unsigned int sample);
extern long X68000_GetAudioBacklogFrames(void);

/* Push exact output frames into the ring buffer via DSound_Send0.
 * At rate=22050 and threshold=10,000,000, clock = 10,000,000 produces
 * exactly 22050 frames, so push in 1-ms (clock=10000) or exact steps. */
static void push_frames(long frames, unsigned long rate)
{
    long pushed = 0;
    while (pushed < frames) {
        long before = X68000_GetAudioBacklogFrames();
        /* 10,000,000 / rate clocks per frame; step generously to hit >= 1 frame */
        long step = (long)((10000000ULL + rate - 1) / rate);
        DSound_Send0(step);
        long after = X68000_GetAudioBacklogFrames();
        pushed += (after - before);
    }
}

static void test_normal_no_trim(void)
{
    short out[256 * 2];
    DSound_Init(22050, 50);
    DSound_SetMaxBacklogFrames(793, 330);  /* 36 ms max, 15 ms target */
    g_opm_level = 4000;

    /* Fill 25 ms (~551 frames): below len(110) + max(793) = 903. */
    push_frames(550, 22050);
    X68000_AudioCallBack(out, 110);

    CHECK(DSound_GetTrimCount() == 0, "normal: backlog under high-water does not trim");
    CHECK(X68000_GetAudioBacklogFrames() >= 430 && X68000_GetAudioBacklogFrames() <= 450,
          "normal: backlog decreases by exactly the callback length");
}

static void test_high_water_trim_and_crossfade(void)
{
    short out[256 * 2];
    DSound_Init(22050, 50);
    DSound_SetMaxBacklogFrames(793, 330);  /* 36 ms max, 15 ms target */

    /* Simulate a hitch/catch-up burst: 60 ms of silent old audio,
     * followed by 60 ms of new AC audio at level 12000. Total ~2646 frames >> 903. */
    g_opm_level = 0;
    push_frames(1323, 22050);
    g_opm_level = 12000;
    push_frames(1323, 22050);

    X68000_AudioCallBack(out, 110);

    CHECK(DSound_GetTrimCount() == 1, "trim: backlog above high-water triggers trim");
    CHECK(X68000_GetAudioBacklogFrames() == 330,
          "trim: backlog drops directly to target (15 ms = 330 frames)");

    /* First sample is 100% old segment (0), sample 32+ is 100% new segment (~12000),
     * and the midpoint of the 32-frame crossfade is ~6000. */
    int amp0  = abs(out[0]);
    int amp16 = abs(out[16 * 2]);
    int amp40 = abs(out[40 * 2]);
    CHECK(amp0 == 0 && amp40 > 10000 && amp16 > 4500 && amp16 < 7500,
          "trim: 32-frame crossfade blends smoothly from old to new audio");
}

static void test_wraparound_trim(void)
{
    short out[256 * 2];
    DSound_Init(22050, 50);
    DSound_SetMaxBacklogFrames(793, 330);
    g_opm_level = 6000;

    /* Advance read/write pointers near the end of the 48000-frame ring buffer. */
    for (int i = 0; i < 470; i++) {
        push_frames(100, 22050);
        X68000_AudioCallBack(out, 100);
    }

    /* Now accumulate 2000 frames crossing the end of the ring buffer. */
    push_frames(2000, 22050);
    unsigned int trims_before = DSound_GetTrimCount();
    X68000_AudioCallBack(out, 128);

    CHECK(DSound_GetTrimCount() == trims_before + 1, "wrap: trim triggers across ring wraparound");
    CHECK(X68000_GetAudioBacklogFrames() == 330, "wrap: backlog equals target after wraparound trim");
}

static void test_disabled_cap_preserves_backlog(void)
{
    short out[256 * 2];
    DSound_Init(22050, 50);
    DSound_SetMaxBacklogFrames(0, 0);  /* macOS behavior: no trim */
    g_opm_level = 3000;

    push_frames(2500, 22050);
    long before = X68000_GetAudioBacklogFrames();
    X68000_AudioCallBack(out, 110);

    CHECK(DSound_GetTrimCount() == 0, "disabled: no trim when max backlog is 0");
    CHECK(X68000_GetAudioBacklogFrames() == before - 110,
          "disabled: full backlog preserved when cap is off");
}

static void test_underrun_refill(void)
{
    short out[256 * 2];
    DSoundMonitorState mon;
    DSound_Init(22050, 50);
    DSound_SetMaxBacklogFrames(793, 330);
    g_opm_level = 2000;
    g_adpcm_no_dma_calls = 0;

    X68000_AudioCallBack(out, 128);
    DSound_GetMonitorState(&mon);
    CHECK(mon.refillCount == 1 && g_adpcm_no_dma_calls == 1,
          "underrun: empty ring triggers refill without ADPCM DMA pull");
    CHECK(X68000_GetAudioBacklogFrames() > 0, "underrun: refill leaves positive slack");
}

static void *producer_thread(void *arg)
{
    (void)arg;
    /* Produces ~20 frames while holding s_sound_send_lock; OPM_Update blocks
     * until the main thread signals release. */
    DSound_Send0(10000);
    return NULL;
}

static void test_underrun_does_not_block_when_lock_held(void)
{
    short out[110 * 2];
    pthread_t th;

    DSound_Init(22050, 50);
    DSound_SetMaxBacklogFrames(793, 330);
    g_opm_level = 8000;

    /* Publish 40 frames first so the ring has partial data (< 110 requested). */
    push_frames(40, 22050);
    long published = X68000_GetAudioBacklogFrames();
    assert(published >= 40 && published < 110);

    pthread_mutex_lock(&g_hook_mu);
    g_hook_arm = 1;
    g_hook_entered = 0;
    g_hook_release = 0;
    pthread_mutex_unlock(&g_hook_mu);

    assert(pthread_create(&th, NULL, producer_thread, NULL) == 0);

    /* Wait until the producer is inside OPM_Update (holding s_sound_send_lock). */
    pthread_mutex_lock(&g_hook_mu);
    while (!g_hook_entered) {
        pthread_cond_wait(&g_hook_cv, &g_hook_mu);
    }
    pthread_mutex_unlock(&g_hook_mu);

    /* Fill output with a sentinel so we verify zero-padding of the missing tail. */
    memset(out, 0x55, sizeof(out));
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    X68000_AudioCallBack(out, 110);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double elapsed_ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;

    /* Release the producer thread only AFTER the callback has already returned!
     * If audio_callback had called pthread_mutex_lock, this would deadlock. */
    long backlog_after_cb = X68000_GetAudioBacklogFrames();

    pthread_mutex_lock(&g_hook_mu);
    g_hook_release = 1;
    pthread_cond_broadcast(&g_hook_cv);
    pthread_mutex_unlock(&g_hook_mu);
    pthread_join(th, NULL);

    int head_nonzero = 0;
    for (long i = 0; i < published; i++) {
        if (out[i * 2] != 0 || out[i * 2 + 1] != 0) head_nonzero = 1;
    }
    int tail_silent = 1;
    for (long i = published; i < 110; i++) {
        if (out[i * 2] != 0 || out[i * 2 + 1] != 0) tail_silent = 0;
    }

    CHECK(elapsed_ms < 20.0, "contention: audio_callback returns immediately without blocking on lock");
    CHECK(head_nonzero && tail_silent,
          "contention: copies published frames and zero-fills the missing tail");
    CHECK(backlog_after_cb == 0,
          "contention: read pointer advances only by published frames (no overrun past pbwp)");
    CHECK(X68000_GetAudioBacklogFrames() > 0,
          "contention: subsequent producer frames appear cleanly once lock releases");
}

int main(void)
{
    test_normal_no_trim();
    test_high_water_trim_and_crossfade();
    test_wraparound_trim();
    test_disabled_cap_preserves_backlog();
    test_underrun_refill();
    test_underrun_does_not_block_when_lock_held();

    if (failures) {
        printf("%d test(s) failed\n", failures);
        return 1;
    }
    printf("all tests passed\n");
    return 0;
}
