/*
 * Copyright (c) 2003 NONAKA Kimihiro
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include    <pthread.h>
#include    "windows.h"
#include    "common.h"
#include    "dswin.h"
#include    "prop.h"
#include    "adpcm.h"
//#include    "mercury.h"
#include    "fmg_wrap.h"
#include    "dc_block.h"
#ifdef __APPLE__
#include    <TargetConditionals.h>
#else
#define TARGET_OS_IPHONE 0
#endif

// Extra samples generated on an underrun. The ring backlog is output latency, so iOS
// keeps the slack small; macOS keeps its original margins.
#if TARGET_OS_IPHONE
#define REFILL_SLACK_CALLBACK 128
#define REFILL_SLACK_SEND     128
#define DSOUND_DEFAULT_MAX_BACKLOG_MS    36
#define DSOUND_DEFAULT_TARGET_BACKLOG_MS 15
#else
#define REFILL_SLACK_CALLBACK 512
#define REFILL_SLACK_SEND     256
#define DSOUND_DEFAULT_MAX_BACKLOG_MS    0
#define DSOUND_DEFAULT_TARGET_BACKLOG_MS 0
#endif

// Use a direct mixing path from the audio callback
// instead of the legacy DSound ring buffer.
#define DSOUND_USE_DIRECT_CALLBACK 0

// Safety limit for temporary buffers (frames)
#define DSOUND_MAX_FRAMES 4096

#define PCMBUF_SIZE 2*2*48000
BYTE pcmbuffer[PCMBUF_SIZE];
BYTE *pcmbufp = pcmbuffer;
BYTE *pbsp = pcmbuffer;
BYTE *pbrp = pcmbuffer, *pbwp = pcmbuffer;
BYTE *pbep = &pcmbuffer[PCMBUF_SIZE];
DWORD ratebase = 44100;
long DSound_PreCounter = 0;

// Emulated time per real time (turbo / no-wait). Sound is produced for
// 1/ratio of the emulated time so the ring buffer fills at the real-time
// rate. Stored as the PreCounter threshold: 10,000,000 x ratio.
static volatile long s_dsound_threshold = 10000000L;
BYTE rsndbuf[PCMBUF_SIZE];
static volatile unsigned int s_dsound_last_callback_bytes = 0;
static volatile unsigned int s_dsound_refill_count = 0;
static volatile unsigned int s_dsound_trim_count = 0;
// High-water backlog cap (bytes) for low-latency playback on iOS. When > 0 and
// the unread ring data exceeds callback_len + max, audio_callback skips oldest
// excess audio down to callback_len + target with a short crossfade.
static long s_dsound_max_backlog_bytes = 0;
static long s_dsound_target_backlog_bytes = 0;
// Frames of mixed audio written to the ring buffer since start (the timeline that
// MIDI byte timestamps refer to). Written by the emulation and by underrun refills.
static volatile long long s_dsound_frames_written = 0;
// Removes the DC offset of the OPM + ADPCM mix (see dc_block.h). Used
// under s_sound_send_lock, or by the direct callback alone.
static DCBlock s_dsound_dc_block;


void audio_callback(void *buffer, int len);


int DSound_Init(unsigned long rate, unsigned long buflen)
{
//    DWORD samples;
    
    printf("Sound Init Sampling Rate:%luHz buflen:%lu\n", rate, buflen );

    // Fix: Initialize audio buffers to silence to prevent noise
    memset(pcmbuffer, 0, PCMBUF_SIZE);
    memset(rsndbuf, 0, PCMBUF_SIZE);
    
    // Reset buffer pointers
    pbsp = pcmbuffer;
    pbrp = pcmbuffer;
    pbwp = pcmbuffer;
    pbep = &pcmbuffer[PCMBUF_SIZE];

    ratebase = (DWORD)rate;
    DCBlock_Init(&s_dsound_dc_block, rate);
    s_dsound_refill_count = 0;
    s_dsound_trim_count = 0;
    if (DSOUND_DEFAULT_MAX_BACKLOG_MS > 0) {
        DSound_SetMaxBacklogFrames(
            (long)((rate * DSOUND_DEFAULT_MAX_BACKLOG_MS) / 1000),
            (long)((rate * DSOUND_DEFAULT_TARGET_BACKLOG_MS) / 1000));
    } else {
        DSound_SetMaxBacklogFrames(0, 0);
    }

    return TRUE;
}

void DSound_SetMaxBacklogFrames(long maxFrames, long targetFrames)
{
    const long maxRingFrames = (long)(PCMBUF_SIZE / 4) - 64;
    if (maxFrames <= 0) {
        __atomic_store_n(&s_dsound_max_backlog_bytes, 0L, __ATOMIC_RELEASE);
        __atomic_store_n(&s_dsound_target_backlog_bytes, 0L, __ATOMIC_RELEASE);
        return;
    }
    if (maxFrames > maxRingFrames) maxFrames = maxRingFrames;
    if (targetFrames < 0) targetFrames = 0;
    if (targetFrames > maxFrames) targetFrames = maxFrames;
    __atomic_store_n(&s_dsound_target_backlog_bytes, targetFrames * 4L, __ATOMIC_RELEASE);
    __atomic_store_n(&s_dsound_max_backlog_bytes, maxFrames * 4L, __ATOMIC_RELEASE);
}

unsigned int DSound_GetTrimCount(void)
{
    return s_dsound_trim_count;
}

void
DSound_Play(void)
{
	ADPCM_SetVolume((BYTE)Config.PCM_VOL);
	OPM_SetVolume((BYTE)Config.OPM_VOL);
}

void
DSound_Stop(void)
{
	ADPCM_SetVolume(0);
	OPM_SetVolume(0);
}

int
DSound_Cleanup(void)
{
    return TRUE;
}

static long DSound_BufferDataBytes(void);

// sound_send runs on the emulation thread (DSound_Send0) and on the audio
// output thread (underrun refill via DSound_Send). It mixes into static
// buffers and advances pbwp, so the two must not overlap.
static pthread_mutex_t s_sound_send_lock = PTHREAD_MUTEX_INITIALIZER;

static void sound_send_locked(int length);

static void sound_send(int length)
{
    pthread_mutex_lock(&s_sound_send_lock);
    sound_send_locked(length);
    pthread_mutex_unlock(&s_sound_send_lock);
}

static void sound_send_locked(int length)
{
    // In direct-callback mode, we generate audio
    // exclusively from X68000_AudioCallBack().
#if DSOUND_USE_DIRECT_CALLBACK
    (void)length;
    return;
#else
    // PSP以外はrate=0が元仕様
    int rate = (ratebase == 22050) ? 0 : 0;

    int remain = length;
    while (remain > 0) {
        int frames = (remain > DSOUND_MAX_FRAMES) ? DSOUND_MAX_FRAMES : remain;
        unsigned int bytesPerFrame = sizeof(short) * 2; // stereo
        unsigned int bufBytes = frames * bytesPerFrame;

        static short adpcmBuf[DSOUND_MAX_FRAMES * 2];
        static short opmBuf[DSOUND_MAX_FRAMES * 2];

        memset(adpcmBuf, 0, bufBytes);
        memset(opmBuf, 0, bufBytes);

        ADPCM_Update(adpcmBuf, frames, rate,
                     (BYTE *)adpcmBuf, ((BYTE *)adpcmBuf) + bufBytes);
        OPM_Update(opmBuf, frames, rate,
                   (BYTE *)opmBuf, ((BYTE *)opmBuf) + bufBytes);

        // Mix into ring buffer with wrap handling
        int samples = frames * 2; // stereo samples
        int writtenSamples = 0;
        // Never lap the reader: if the output can't keep up, drop the newest
        // samples rather than overwrite ones that haven't played.
        if (DSound_BufferDataBytes() + samples * (long)sizeof(short)
                >= (long)(pbep - pbsp) - 4) {
            remain -= frames;
            continue;
        }
        BYTE *writePtr = __atomic_load_n(&pbwp, __ATOMIC_RELAXED);
        while (writtenSamples < samples) {
            int bytesToEnd = (int)(pbep - writePtr);
            int samplesToEnd = bytesToEnd / sizeof(short);
            int chunkSamples = samples - writtenSamples;
            if (chunkSamples > samplesToEnd) {
                chunkSamples = samplesToEnd;
            }

            short *out = (short *)writePtr;
            int mixStart = writtenSamples;
            for (int i = 0; i < chunkSamples; i++) {
                int v = (int)adpcmBuf[mixStart + i] + (int)opmBuf[mixStart + i];
                out[i] = DCBlock_Process(&s_dsound_dc_block, (mixStart + i) & 1, v);
            }

            int bytesWritten = chunkSamples * (int)sizeof(short);
            writePtr += bytesWritten;
            if (writePtr >= pbep) {
                writePtr = pbsp + (writePtr - pbep);
            }
            writtenSamples += chunkSamples;
        }
        __atomic_store_n(&pbwp, writePtr, __ATOMIC_RELEASE);

        remain -= frames;
    }
    s_dsound_frames_written += length;
 #endif
}

static long DSound_BufferDataBytes(void)
{
    BYTE *rp = __atomic_load_n(&pbrp, __ATOMIC_ACQUIRE);
    BYTE *wp = __atomic_load_n(&pbwp, __ATOMIC_ACQUIRE);
    if (rp <= wp) {
        return (long)(wp - rp);
    }
    return (long)((pbep - rp) + (wp - pbsp));
}

// Position of the emulated moment "now" on the audio timeline, in output frames:
// frames written so far plus the fraction accumulated for the next frame.
double X68000_GetAudioFramePosition(void)
{
    return (double)s_dsound_frames_written + (double)DSound_PreCounter / 10000000.0;
}

unsigned long DSound_GetRate(void)
{
    return ratebase;
}

// Frames of mixed OPM/ADPCM audio generated by the emulation but not yet handed to
// the host audio callback. Used to line internal MIDI modules up with FM/ADPCM.
long X68000_GetAudioBacklogFrames(void)
{
    return DSound_BufferDataBytes() / (long)(sizeof(short) * 2);
}

void DSound_GetMonitorState(DSoundMonitorState* state)
{
    if (!state) return;
    state->ratebase = ratebase;
    state->preCounter = DSound_PreCounter;
    state->bufferBytes = (long)(pbep - pbsp);
    state->dataBytes = DSound_BufferDataBytes();
    state->freeBytes = state->bufferBytes - state->dataBytes;
    state->readOffset = (long)(pbrp - pbsp);
    state->writeOffset = (long)(pbwp - pbsp);
    state->lastCallbackBytes = s_dsound_last_callback_bytes;
    state->refillCount = s_dsound_refill_count;
    state->directCallback = DSOUND_USE_DIRECT_CALLBACK;
}

void DSound_SetSpeed(double ratio)
{
    if (!(ratio >= 1.0)) ratio = 1.0;   // also catches NaN
    if (ratio > 64.0) ratio = 64.0;
    s_dsound_threshold = (long)(10000000.0 * ratio);
    ADPCM_SetLimitBacklog(ratio > 1.01);
}

void FASTCALL DSound_Send0(long clock)
{
    int length = 0;
    const long threshold = s_dsound_threshold;

#if 1
	DSound_PreCounter += (ratebase * clock);
    while (DSound_PreCounter >= threshold)
   {
        length++;
        DSound_PreCounter -= threshold;
    }

    if (length == 0)
        return;
#else
#endif
//	printf("%d %d\n", length, DSound_PreCounter);
    sound_send(length);
}

// Underrun refill from the audio output callback, i.e. off the emulation
// thread. ADPCM must not start DMA from here: DMA reads guest memory and
// I/O while the emulation thread is running the same devices.
// Uses trylock so a real-time audio callback (RemoteIO) never blocks on the
// emulation thread; returns 1 if refilled, 0 if the lock was held.
static int FASTCALL DSound_TrySend(int length)
{
    if (pthread_mutex_trylock(&s_sound_send_lock) != 0) {
        return 0;
    }
    ADPCM_SetNoDmaPull(1);
    sound_send_locked(length);
    ADPCM_SetNoDmaPull(0);
    pthread_mutex_unlock(&s_sound_send_lock);
    return 1;
}

void X68000_AudioCallBack(void* buffer, const unsigned int sample)
{
#if DSOUND_USE_DIRECT_CALLBACK
    // Direct mixing path: generate ADPCM and OPM into separate
    // temporary buffers, then mix into the host buffer. This
    // prevents OPM_Update() from overwriting ADPCM-only regions.

    // Safety limit for temporary buffers
    enum { DSOUND_MAX_FRAMES = 4096 };
    static short adpcmBuf[DSOUND_MAX_FRAMES * 2];
    static short opmBuf[DSOUND_MAX_FRAMES * 2];

    unsigned int frames = sample;
    if (frames > DSOUND_MAX_FRAMES) {
        frames = DSOUND_MAX_FRAMES;
    }

    unsigned int bytesPerFrame = sizeof(short) * 2; // stereo
    unsigned int bufBytes = frames * bytesPerFrame;

    // Clear temporary buffers
    memset(adpcmBuf, 0x00, bufBytes);
    memset(opmBuf, 0x00, bufBytes);

    // PSP 以外は rate == 0 を渡すのが元の実装
    int rate = 0;

    // Generate ADPCM into temporary buffer
    ADPCM_Update(adpcmBuf, frames, rate,
                 (BYTE *)adpcmBuf, ((BYTE *)adpcmBuf) + bufBytes);

    // Generate OPM into temporary buffer
    OPM_Update(opmBuf, frames, rate,
               (BYTE *)opmBuf, ((BYTE *)opmBuf) + bufBytes);

    // Mix into host buffer with 16-bit clipping
    short *out = (short *)buffer;
    unsigned int totalSamples = frames * 2; // stereo samples
    for (unsigned int i = 0; i < totalSamples; i++) {
        int v = (int)adpcmBuf[i] + (int)opmBuf[i];
        out[i] = DCBlock_Process(&s_dsound_dc_block, (int)(i & 1), v);
    }

    // If sample > frames (rare), zero the tail to avoid garbage
    if (sample > frames) {
        unsigned int tailSamples = (sample - frames) * 2;
        memset(out + totalSamples, 0x00, tailSamples * sizeof(short));
    }
#else
    int size = sample * sizeof(unsigned short) * 2;
    audio_callback(buffer, size);
#endif
}


static void copy_from_ring(BYTE *dst, long offsetBytes, long lenBytes, long ringBytes)
{
   long first = ringBytes - offsetBytes;
   if (first >= lenBytes) {
      memcpy(dst, pbsp + offsetBytes, (size_t)lenBytes);
   } else {
      memcpy(dst, pbsp + offsetBytes, (size_t)first);
      memcpy(dst + first, pbsp, (size_t)(lenBytes - first));
   }
}

void audio_callback(void *buffer, int len)
{
   long ringBytes, datalen, readOffset;
   long maxBacklog, targetBacklog;
   BYTE *rp, *wp;

   if (len <= 0) return;
   s_dsound_last_callback_bytes = (unsigned int)len;

   ringBytes = (long)(pbep - pbsp);
   if ((long)len >= ringBytes) {
      memset(buffer, 0, (size_t)len);
      return;
   }

   rp = __atomic_load_n(&pbrp, __ATOMIC_RELAXED);
   wp = __atomic_load_n(&pbwp, __ATOMIC_ACQUIRE);
   datalen = (rp <= wp) ? (long)(wp - rp) : (long)((pbep - rp) + (wp - pbsp));

   // Cap accumulated backlog (e.g. after a disk-load hitch or pause/resume) by
   // skipping the oldest excess audio with a short linear crossfade.
   maxBacklog = __atomic_load_n(&s_dsound_max_backlog_bytes, __ATOMIC_ACQUIRE);
   targetBacklog = __atomic_load_n(&s_dsound_target_backlog_bytes, __ATOMIC_ACQUIRE);
   if (maxBacklog > 0 && datalen > (long)len + maxBacklog) {
      long dropBytes = (datalen - ((long)len + targetBacklog)) & ~3L;
      if (dropBytes > 0) {
         long oldOff = (long)(rp - pbsp);
         long newOff = (oldOff + dropBytes) % ringBytes;
         long ringFrames = ringBytes / 4;
         long outFrames = (long)len / 4;
         long dropFrames = dropBytes / 4;
         long fadeFrames = 32;
         if (fadeFrames > outFrames) fadeFrames = outFrames;
         if (fadeFrames > dropFrames) fadeFrames = dropFrames;

         short *out = (short *)buffer;
         long oldFrameBase = oldOff / 4;
         long newFrameBase = newOff / 4;
         for (long i = 0; i < fadeFrames; i++) {
            const short *sOld = (const short *)(pbsp + (((oldFrameBase + i) % ringFrames) * 4));
            const short *sNew = (const short *)(pbsp + (((newFrameBase + i) % ringFrames) * 4));
            long wNew = i;
            long wOld = fadeFrames - i;
            out[i * 2]     = (short)((sOld[0] * wOld + sNew[0] * wNew) / fadeFrames);
            out[i * 2 + 1] = (short)((sOld[1] * wOld + sNew[1] * wNew) / fadeFrames);
         }

         long remainBytes = (long)len - fadeFrames * 4;
         if (remainBytes > 0) {
            long copyOff = (newOff + fadeFrames * 4) % ringBytes;
            copy_from_ring((BYTE *)buffer + fadeFrames * 4, copyOff, remainBytes, ringBytes);
         }

         BYTE *nextRp = pbsp + ((newOff + len) % ringBytes);
         __atomic_store_n(&pbrp, nextRp, __ATOMIC_RELEASE);
         s_dsound_trim_count++;
         return;
      }
   }

   if (datalen < (long)len) {
      int slack = ((long)(pbep - rp) < (long)len) ? REFILL_SLACK_SEND : REFILL_SLACK_CALLBACK;
      int extra_samples = (((int)len - (int)datalen) / 4) + slack;
      if (DSound_TrySend(extra_samples)) {
         s_dsound_refill_count++;
         wp = __atomic_load_n(&pbwp, __ATOMIC_ACQUIRE);
         datalen = (rp <= wp) ? (long)(wp - rp) : (long)((pbep - rp) + (wp - pbsp));
      }
   }

   readOffset = (long)(rp - pbsp);
   long copyBytes = (datalen < (long)len) ? (datalen & ~3L) : (long)len;
   if (copyBytes > 0) {
      copy_from_ring((BYTE *)buffer, readOffset, copyBytes, ringBytes);
      BYTE *nextRp = pbsp + ((readOffset + copyBytes) % ringBytes);
      __atomic_store_n(&pbrp, nextRp, __ATOMIC_RELEASE);
   }
   if (copyBytes < (long)len) {
      memset((BYTE *)buffer + copyBytes, 0, (size_t)((long)len - copyBytes));
   }
}
