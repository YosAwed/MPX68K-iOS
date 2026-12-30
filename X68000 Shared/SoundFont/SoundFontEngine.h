// SoundFont 2 synthesizer that stands in for the internal SC-55 or MT-32 when the
// module's ROMs are missing. MPX68K's own code; no sampled material is included.
#ifndef X68_SOUNDFONT_ENGINE_H
#define X68_SOUNDFONT_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// The module whose MIDI data the engine understands.
enum { X68SF_MODE_GS = 0, X68SF_MODE_MT32 = 1 };

enum { X68SF_PART_COUNT = 16 };

typedef struct X68SoundFont X68SoundFont;

// Not thread safe: use one instance from one thread (or serial queue) at a time.

/// Maps the file (samples are paged in as they are played) and resets the module.
/// NULL if it is not a usable SoundFont 2 file (SF3, truncated, no presets).
X68SoundFont *X68SF_Open(const char *path, int mode, double sampleRate);
void X68SF_Close(X68SoundFont *sf);
/// Power-on state.
void X68SF_Reset(X68SoundFont *sf);
/// One complete MIDI message, SysEx included (F0 ... F7).
void X68SF_Send(X68SoundFont *sf, const uint8_t *bytes, size_t count);
void X68SF_Render(X68SoundFont *sf, float *left, float *right, size_t frames);

/// The SoundFont preset part 0-15 plays (GS: part = default MIDI channel; MT-32: 0-7
/// melodic, 8 rhythm). False if there is none. bank 128 is percussion.
bool X68SF_GetPartPreset(const X68SoundFont *sf, int part, int *bank, int *program);
int X68SF_ActiveVoices(const X68SoundFont *sf);

/// Whether the file at `path` can be opened.
bool X68SF_IsUsable(const char *path);

#ifdef __cplusplus
}
#endif
#endif
