/* CYBER STICK (analog mode) on joystick port 1: the report as Sharp's driver
 * algorithm reads it at different CPU clocks and polling speeds, the idle lines,
 * a restarted report, and the plain digital joystick when the CYBER STICK is off.
 */
#include <assert.h>
#include <stdio.h>
#include "common.h"
#include "joystick.h"

void X68000_Joystick_Set(BYTE num, BYTE data);   /* joystick.c, used by the app */

/* Emulated CPU: cycles of the running slice; the "main loop" below closes slices. */
static int in_slice = 0;
int WinX68k_CyclesInSlice(void) { return in_slice; }

static void run(int cycles)
{
	in_slice += cycles;
	if (in_slice >= 1000) {         /* a slice ends now and then, mid-report too */
		Joystick_CPUSliceDone(in_slice);
		in_slice = 0;
	}
}

static int poll_cycles = 40;           /* one polling loop iteration */
static long reads = 0;

static BYTE port(void)
{
	run(poll_cycles);
	++reads;
	return Joystick_Read(0);
}

static void req(int high) { Joystick_Write(0, high ? 0xff : 0x00); }

#define LH(v)  (((v) >> 5) & 1)
#define ACK(v) (((v) >> 6) & 1)

/* Polls until (port & mask) == want; fails after a generous timeout. */
static BYTE wait_for(BYTE mask, BYTE want)
{
	for (int i = 0; i < 10000; ++i) {
		BYTE v = port();
		if ((v & mask) == want) return v;
	}
	fprintf(stderr, "timeout waiting for %02x/%02x\n", mask, want);
	assert(0);
	return 0;
}

/* Sharp's X68000 driver: falling edge, then per pair of nibbles wait L/H low,
 * ACK low, read; wait L/H high, ACK low, read; raise REQ after eight. */
static void read_sharp(BYTE nib[12])
{
	req(1);
	run(100);
	req(0);
	for (int i = 0; i < 12; i += 2) {
		wait_for(0x20, 0x00);
		nib[i] = wait_for(0x40, 0x00) & 0x0f;
		wait_for(0x20, 0x20);
		nib[i + 1] = wait_for(0x40, 0x00) & 0x0f;
		if (i + 2 == 8) req(1);
	}
	req(1);
}

static void check_report(const BYTE *n, int count, BYTE y, BYTE x, BYTE z, BYTE ab)
{
	/* ab: bit 1 = A released, bit 0 = B released (active low like the stick) */
	assert(n[0] == (BYTE)((ab << 2) | 0x03));
	assert(n[1] == 0x0f);
	assert(((n[2] << 4) | n[6]) == y);
	assert(((n[3] << 4) | n[7]) == x);
	assert(((n[4] << 4) | n[8]) == z);
	assert(((n[5] << 4) | n[9]) == 0x00);
	if (count > 10) assert(n[10] == (BYTE)((ab << 2) | 0x03));
	if (count > 11) assert(n[11] == 0x0f);
}

/* Read the 12-bit active-low word in the same order as AJOY.S. Exercise
 * every combination, including the separate and combined A/B triggers. */
static void check_analog_input(void)
{
	BYTE n[12];
	X68000_Joystick_Set(0, 0);
	X68000_Joystick_SetThrottle(0, 0x5a);
	for (unsigned mask = 0; mask < 1024; ++mask) {
		unsigned individual = mask >> 6;  /* A B A' B' */
		unsigned other = mask & 63;       /* C D E1 E2 START SELECT */
		unsigned combined = (individual | (individual >> 2)) & 3;
		BYTE x = (BYTE)mask, y = (BYTE)(255 - x);
		X68000_Joystick_SetCyberInput(0, x, y, (individual << 8) | other);
		read_sharp(n);
		unsigned word = (n[10] << 8) | (n[0] << 4) | n[1];
		assert((word ^ 0xfff) == ((individual << 8) | (combined << 6) | other));
		assert(((n[2] << 4) | n[6]) == y);
		assert(((n[3] << 4) | n[7]) == x);
		assert(((n[4] << 4) | n[8]) == 0x5a);
		assert(n[11] == 0xf);
	}
	/* Reconnecting the stick must not restore buttons from the previous mode. */
	X68000_Joystick_SetCyberStick(0, 0);
	X68000_Joystick_SetCyberStick(0, 1);
	read_sharp(n);
	check_report(n, 12, 128, 128, 0x5a, 3);
}

/* Pressed buttons in one report, in the AJOY.X positions (A = 0x800 ... SELECT = 1). */
static unsigned read_pressed(void)
{
	BYTE n[12];
	read_sharp(n);
	return (((n[10] << 8) | (n[0] << 4) | n[1]) ^ 0xfff) & 0xf3f;
}

/* Rapid fire and held-on fire, timed in emulated CPU cycles from the press. */
static void check_rapid(void)
{
	const int half = 10 * 1000000 / (2 * 10);   /* 10 MHz, 10 presses per second */
	X68000_Joystick_Set(0, 0);
	Joystick_SetCPUClockMHz(10);
	X68000_Joystick_SetCyberRapid(0, 0x800, 0, 10);
	X68000_Joystick_SetCyberInput(0, 0x80, 0x80, 0x800 | 0x20);   /* A (rapid) and C */
	assert(read_pressed() == (0x800 | 0x20));
	run(half);
	assert(read_pressed() == 0x20);              /* A released for the second half */
	run(half);
	assert(read_pressed() == (0x800 | 0x20));
	run(half / 2);
	X68000_Joystick_SetCyberInput(0, 0x80, 0x80, 0);
	assert(read_pressed() == 0);
	X68000_Joystick_SetCyberInput(0, 0x80, 0x80, 0x800);
	assert(read_pressed() == 0x800);             /* a new press fires at once */
	/* Held-on B fires untouched and alternates; plain A is not affected. */
	X68000_Joystick_SetCyberRapid(0, 0, 0x400, 10);
	X68000_Joystick_SetCyberInput(0, 0x80, 0x80, 0);
	assert(read_pressed() == 0x400);
	run(half);
	assert(read_pressed() == 0);
	X68000_Joystick_SetCyberInput(0, 0x80, 0x80, 0x800);
	assert(read_pressed() == 0x800);
	run(half);
	assert(read_pressed() == (0x800 | 0x400));
	/* Rapid fire also covers the legacy digital trigger A. */
	X68000_Joystick_SetCyberRapid(0, 0x800, 0, 10);
	X68000_Joystick_SetCyberInput(0, 0x80, 0x80, 0);
	X68000_Joystick_Set(0, JOY_TRG2);
	assert(read_pressed() == 0x800);
	run(half);
	assert(read_pressed() == 0);
	X68000_Joystick_Set(0, 0);
	X68000_Joystick_SetCyberRapid(0, 0, 0, 12);
	assert(read_pressed() == 0);
}

int main(void)
{
	BYTE nib[12];

	Joystick_Init();
	Joystick_SetCPUClockMHz(10);

	/* Off: the ordinary digital joystick. */
	X68000_Joystick_Set(0, JOY_UP | JOY_TRG2);
	Joystick_Update();
	assert(!X68000_Joystick_IsCyberStick(0));
	assert(Joystick_Read(0) == (BYTE)~(JOY_UP | JOY_TRG2));

	/* On: idle lines are L/H low, ACK high, data all ones. */
	X68000_Joystick_SetCyberStick(0, 1);
	assert(X68000_Joystick_IsCyberStick(0));
	assert(!X68000_Joystick_IsCyberStick(1));
	assert(Joystick_Read(0) == 0xdf);

	/* Stick up, trigger A, throttle 0x3c, read the Sharp way at 10 MHz. */
	X68000_Joystick_SetThrottle(0, 0x3c);
	assert(X68000_Joystick_CyberStickRequests(0) == 0);
	read_sharp(nib);
	assert(X68000_Joystick_CyberStickRequests(0) == 1);
	check_report(nib, 12, 0x00, 0x80, 0x3c, 0x01);
	/* After the report the lines go idle again. */
	run(1000);
	assert(Joystick_Read(0) == 0xdf);

	/* Down-right, trigger B, full throttle forward, at 24 MHz. */
	Joystick_SetCPUClockMHz(24);
	X68000_Joystick_Set(0, JOY_DOWN | JOY_RIGHT | JOY_TRG1);
	X68000_Joystick_SetThrottle(0, 0x00);
	read_sharp(nib);
	check_report(nib, 12, 0xff, 0xff, 0x00, 0x02);

	/* A slow poller (still more than one read per 10 us half step). */
	poll_cycles = 200;
	X68000_Joystick_Set(0, JOY_LEFT);
	X68000_Joystick_SetThrottle(0, 0xc8);
	read_sharp(nib);
	check_report(nib, 12, 0x80, 0x00, 0xc8, 0x03);

	/* A new falling edge in the middle of a report starts over with fresh data. */
	poll_cycles = 40;
	req(1);
	req(0);
	run(24 * 120);                  /* a few nibbles into the report */
	X68000_Joystick_Set(0, JOY_UP);
	X68000_Joystick_SetThrottle(0, 0x80);
	read_sharp(nib);
	check_report(nib, 12, 0x00, 0x80, 0x80, 0x03);

	check_analog_input();
	check_rapid();
	X68000_Joystick_Set(0, JOY_UP);

	/* Switching it off returns to the digital joystick (pin 8 low selects the
	 * ordinary lines; px68k uses pin 8 high for a 6-button pad's extra ones). */
	X68000_Joystick_SetCyberStick(0, 0);
	req(0);
	Joystick_Update();
	assert(Joystick_Read(0) == (BYTE)~JOY_UP);

	/* Sub-frame tap latch (enabled on iOS by default; tested explicitly here). */
	Joystick_SetLatchShortPress(1);
	X68000_Joystick_Set(0, 0);
	Joystick_Update();
	assert(Joystick_Read(0) == 0xff);
	X68000_Joystick_Set(0, JOY_DOWN);
	X68000_Joystick_Set(0, 0);
	Joystick_Update();
	assert(Joystick_Read(0) == (BYTE)~JOY_DOWN);
	Joystick_Update();
	assert(Joystick_Read(0) == 0xff);

	/* Rapid direction reversal between frames does not assert opposite axes together. */
	X68000_Joystick_Set(0, JOY_UP);
	X68000_Joystick_Set(0, JOY_DOWN);
	Joystick_Update();
	assert(Joystick_Read(0) == (BYTE)~JOY_DOWN);

	/* Holding then releasing clears on the immediate next frame without extra hold. */
	X68000_Joystick_Set(0, JOY_TRG1);
	Joystick_Update();
	assert(Joystick_Read(0) == (BYTE)~JOY_TRG1);
	X68000_Joystick_Set(0, 0);
	Joystick_Update();
	assert(Joystick_Read(0) == 0xff);

	/* Physical gamepad sequence (JoyController.directionPadValue updates UP,
	 * DOWN, LEFT, RIGHT in four separate calls): releasing any held direction
	 * must take effect on the very next Joystick_Update(). */
	{
		const BYTE dirs[4] = { JOY_UP, JOY_DOWN, JOY_LEFT, JOY_RIGHT };
		for (int d = 0; d < 4; ++d) {
			BYTE held = dirs[d];
			X68000_Joystick_Set(0, held);
			Joystick_Update();
			assert(Joystick_Read(0) == (BYTE)~held);
			/* Four calls in UP -> DOWN -> LEFT -> RIGHT order clearing all axes. */
			BYTE cur = held;
			for (int k = 0; k < 4; ++k) {
				cur &= (BYTE)~dirs[k];
				X68000_Joystick_Set(0, cur);
			}
			Joystick_Update();
			assert(Joystick_Read(0) == 0xff);
		}
	}

	/* Compound virtual-pad input: while RIGHT is held across a frame boundary,
	 * pressing TRG1 and then releasing RIGHT before the next update must leave
	 * only TRG1 asserted (not RIGHT | TRG1). */
	X68000_Joystick_Set(0, JOY_RIGHT);
	Joystick_Update();
	assert(Joystick_Read(0) == (BYTE)~JOY_RIGHT);
	X68000_Joystick_Set(0, JOY_RIGHT | JOY_TRG1);
	X68000_Joystick_Set(0, JOY_TRG1);
	Joystick_Update();
	assert(Joystick_Read(0) == (BYTE)~JOY_TRG1);

	/* With latch disabled (macOS behavior), sub-frame press+release stays level-only. */
	Joystick_SetLatchShortPress(0);
	X68000_Joystick_Set(0, 0);
	Joystick_Update();
	X68000_Joystick_Set(0, JOY_DOWN);
	X68000_Joystick_Set(0, 0);
	Joystick_Update();
	assert(Joystick_Read(0) == 0xff);

	printf("PASS: CYBER STICK reports (1024 button combinations, 256 axis levels, Sharp driver reads at 10 / 24 MHz, slow polling, restart, rapid fire), idle lines, digital fallback (%ld port reads)\n", reads);
	return 0;
}
