#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
// Single instance. All calls must use the same serial worker queue.
// Renders at 64 kHz. The wave ROMs are given as three banks of equal size.
bool X68Native_Load(const uint8_t *cpu, size_t cpuSize, const uint8_t *control, size_t size, const uint8_t *a,
                    const uint8_t *b, const uint8_t *c, size_t bytes);
void X68Native_Unload(void);
void X68Native_Reset(void);
bool X68Native_Send(const uint8_t *bytes, size_t count);
bool X68Native_Render(float *left, float *right, size_t frames);

// Snapshot of the front panel for UI display (safe to call from any thread).
typedef struct {
    bool active;
    uint8_t part;            // 0..15 (A01..A16)
    uint8_t program;         // 0..127 (001..128)
    uint8_t bank;            // 0..127
    uint8_t level;           // 0..127
    uint8_t pan;             // 0 = RND, 1..127 (64 = center)
    uint8_t reverb;          // 0..127
    uint8_t chorus;          // 0..127
    int8_t keyShift;         // -24..+24
    uint8_t midiChannel;     // 0..15, or 16 for OFF
    char instrumentName[13]; // NUL-terminated ASCII name (up to 12 chars)
    uint8_t partLevels[16];  // 0..16 bar levels for parts 1..16
} X68NativePanelState;

bool X68Native_GetPanelState(X68NativePanelState *out);

enum { X68NATIVE_PART_COUNT = 16 };
/// What one part is playing.
typedef struct {
    /// Sounding keys: MIDI note n is bit n % 64 of keys[n / 64], with the key shifts of the
    /// part and the unit (as received on a drum part). A released key stays until its sound
    /// has ended.
    uint64_t keys[2];
    /// The sounding keys that are down or held by a pedal.
    uint64_t heldKeys[2];
    /// Notes started on this part since the synth was loaded or reset (wraps around).
    uint32_t noteOns;
    /// The part's bar on the front panel, 0..16, measured from its sound.
    uint8_t level;
    /// 0 = random, 1..127 (64 = centre).
    uint8_t pan;
    bool isRhythm;
    /// NUL-terminated name of the instrument, or of the drum set on a drum part.
    char instrumentName[13];
} X68NativePartState;

// The X68NATIVE_PART_COUNT parts as of the last panel update (every 8 ms of sound); may be
// called from any thread. False (and `parts` untouched) when no synth is loaded.
bool X68Native_GetParts(X68NativePartState *parts);
#ifdef __cplusplus
}
#endif
