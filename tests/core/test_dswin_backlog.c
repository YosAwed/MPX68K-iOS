/* Host-side unit tests for dswin.c's ring-buffer backlog cap and crossfade. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

int main(void)
{
    test_normal_no_trim();
    test_high_water_trim_and_crossfade();
    test_wraparound_trim();
    test_disabled_cap_preserves_backlog();
    test_underrun_refill();

    if (failures) {
        printf("%d test(s) failed\n", failures);
        return 1;
    }
    printf("all tests passed\n");
    return 0;
}
