#ifndef _WINX68K_FETCH_PADDING_H
#define _WINX68K_FETCH_PADDING_H

// Zeroed bytes behind every buffer the CPU can run code from. The 68000 core
// looks at where its code comes from when it jumps and at the start of each
// slice, so within one slice (CLOCK_SLICE cycles) it can read a little past the
// end. Not part of the emulated memory: never saved, loaded or mapped.
#define FETCH_PADDING 0x1000

#endif //_WINX68K_FETCH_PADDING_H
