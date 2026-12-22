// JOYSTICK.C - joystick support for WinX68k

#include "common.h"
#include "prop.h"
#include "joystick.h"
#include "winx68k.h"
//#include "winui.h"
#include "keyboard.h"
#ifdef __APPLE__
#include <TargetConditionals.h>
#else
#define TARGET_OS_IPHONE 0
#endif


BYTE joy[2];
BYTE JoyKeyState;
BYTE JoyKeyState0;
BYTE JoyKeyState1;
BYTE JoyState0[2];
BYTE JoyState1[2];


BYTE JoyPortData[2];

// ---------------------------------------------------------------------------
//  CYBER STICK in analog mode
// ---------------------------------------------------------------------------
// The protocol follows MAME's micomxe1a.cpp (Dempa XE-1A family, BSD-3-Clause,
// Vas Crabb). A falling edge on REQ (joystick pin 8, PPI port C bit 4 / 5) makes the
// stick latch its state and send twelve nibbles on D0-D3 (port bits 0-3) by itself;
// the host cannot pace it and polls two lines:
//   L/H (pin 6, port bit 5): which half of a byte is on D0-D3 (low for nibbles 1, 3, ...)
//   ACK (pin 7, port bit 6): low while the nibble is valid
// Nibbles (D3..D0, buttons active low):
//    1: (A or A') (B or B') C D        2: E1 E2 START SELECT
//    3: Y7-4   4: X7-4   5: throttle 7-4   6: channel 3 7-4
//    7: Y3-0   8: X3-0   9: throttle 3-0  10: channel 3 3-0
//   11: A B A' B'     12: 1111
// Timing as in MAME: the first nibble is ready 50 us after the edge, each half step
// (L/H change with ACK high, then data with ACK low) takes 10 us. Sharp's driver and
// the CSK-style algorithm used by some games both read this.

#define CYBER_START_US		50
#define CYBER_HALF_STEP_US	10
#define CYBER_NIBBLES		12

typedef struct {
	int enabled;
	BYTE throttle;
	// X (bits 7-0), Y (15-8) and pressed buttons (31-16), stored as one word so the
	// emulation thread never latches X, Y and the buttons from different UI updates.
	uint32_t input;
	BYTE nibble[CYBER_NIBBLES];
	int active;			// a report is being sent
	uint64_t start;		// clock ticks at which the first nibble's half steps begin
	unsigned requests;	// reports requested so far (REQ falling edges)
    // One snapshot of the two 12-bit button masks and the 8-bit rate.
    uint32_t rapid;
    uint16_t rapid_down;
    uint64_t rapid_start[12];  // first latch of each button's current press
} CyberStick;

#define CYBER_INPUT(x, y, buttons)	((uint32_t)(x) | ((uint32_t)(y) << 8) | ((uint32_t)((buttons) & 0x0f3f) << 16))
#define CYBER_CENTER			CYBER_INPUT(0x80, 0x80, 0)

static CyberStick cyber[2] = {
    { .throttle = 0x80, .input = CYBER_CENTER },
    { .throttle = 0x80, .input = CYBER_CENTER },
};
static uint64_t cpu_cycles = 0;		// cycles of the finished CPU slices
// One CPU cycle is clock_den ticks, so even the XVI has an integer ticks/us.
static int clock_num = 10, clock_den = 1;

void Joystick_CPUSliceDone(int cycles)
{
	if (cycles > 0) cpu_cycles += (uint64_t)cycles;
}

void Joystick_SetCPUClockMHz(long mhz)
{
    int num, den;
    WinX68k_ClockRatio(mhz, &num, &den);
    if (num == clock_num && den == clock_den) return;
    clock_num = num;
    clock_den = den;
    // Old timestamps are in a different time base.
    for (int i = 0; i < 2; ++i) {
        cyber[i].rapid_down = 0;
        cyber[i].active = 0;
    }
}

static uint64_t Joystick_Now(void)
{
	int done = WinX68k_CyclesInSlice();
    return (cpu_cycles + (uint64_t)((done > 0) ? done : 0)) * clock_den;
}

static BYTE s_JoyData[2] = { 0xff, 0xff };
static BYTE s_JoyPendingPress[2] = { 0x00, 0x00 };
static int s_JoyLatchShortPress = TARGET_OS_IPHONE;

void Joystick_SetLatchShortPress(int enabled)
{
	s_JoyLatchShortPress = enabled ? 1 : 0;
	if (!s_JoyLatchShortPress) {
		s_JoyPendingPress[0] = 0;
		s_JoyPendingPress[1] = 0;
	}
}

void X68000_Joystick_SetCyberInput(BYTE num, BYTE x, BYTE y, uint16_t buttons)
{
	if (num > 1) return;
	__atomic_store_n(&cyber[num].input, CYBER_INPUT(x, y, buttons), __ATOMIC_RELAXED);
}

void X68000_Joystick_SetCyberRapid(BYTE num, uint16_t rapid, uint16_t hold, unsigned hz)
{
	if (num > 1) return;
	if (hz < 1) hz = 1;
	if (hz > 30) hz = 30;
    const uint32_t settings = (rapid & 0x0f3fu) | ((hold & 0x0f3fu) << 12) | (hz << 24);
    __atomic_store_n(&cyber[num].rapid, settings, __ATOMIC_RELAXED);
}

void X68000_Joystick_SetCyberStick(BYTE num, int enabled)
{
	if (num > 1) return;
	cyber[num].enabled = enabled ? 1 : 0;
	X68000_Joystick_SetCyberInput(num, 0x80, 0x80, 0);
	cyber[num].rapid_down = 0;
	cyber[num].active = 0;
	s_JoyPendingPress[num] = 0;
}

int X68000_Joystick_IsCyberStick(BYTE num)
{
	return (num <= 1) ? cyber[num].enabled : 0;
}

void X68000_Joystick_SetThrottle(BYTE num, BYTE value)
{
	if (num <= 1) cyber[num].throttle = value;
}

unsigned X68000_Joystick_CyberStickRequests(BYTE num)
{
	return (num <= 1) ? cyber[num].requests : 0;
}

// Snapshot all channels on REQ. Legacy digital sources still supply full deflection and A/B.
static void Cyber_Latch(BYTE num, BYTE digital)
{
	CyberStick *c = &cyber[num];
	const uint32_t input = __atomic_load_n(&c->input, __ATOMIC_RELAXED);
	const BYTE y = !(digital & JOY_UP) ? 0x00 : !(digital & JOY_DOWN) ? 0xff : (BYTE)(input >> 8);
	const BYTE x = !(digital & JOY_LEFT) ? 0x00 : !(digital & JOY_RIGHT) ? 0xff : (BYTE)input;
	const BYTE z = c->throttle;
	const BYTE ch3 = 0x00;
	uint16_t pressed = (uint16_t)(input >> 16);
	if (!(digital & JOY_TRG2)) pressed |= 0x800;
	if (!(digital & JOY_TRG1)) pressed |= 0x400;

    // Each button starts in its own pressed half-period, even while another
    // trigger is in the released half of AUTO or HOLD.
    const uint32_t settings = __atomic_load_n(&c->rapid, __ATOMIC_RELAXED);
    const uint16_t hold = (settings >> 12) & 0xfff;
    const uint16_t down = (pressed & settings & 0xfff) | hold;
    pressed |= hold;
    if (down) {
        const uint64_t now = Joystick_Now();
        const unsigned hz = settings >> 24;
        const uint64_t ticks_per_second = (uint64_t)clock_num * 1000000;
        for (unsigned i = 0; i < 12; ++i) {
            const uint16_t bit = 1u << i;
            if (!(down & bit)) continue;
            if (!(c->rapid_down & bit)) c->rapid_start[i] = now;
            const uint64_t elapsed = now - c->rapid_start[i];
            if ((elapsed * (2 * hz) / ticks_per_second) & 1) pressed &= ~bit;
        }
    }
    c->rapid_down = down;

	// Sharp AJOY.X reads nibbles 11, 1, 2 as one active-low trigger word.
	// A' and B' also operate the corresponding combined triggers in nibble 1.
	if (pressed & 0xa00) pressed |= 0x80;
	if (pressed & 0x500) pressed |= 0x40;
	const uint16_t triggers = (uint16_t)~pressed;
	BYTE *n = c->nibble;
	n[0] = (triggers >> 4) & 0x0f;
	n[1] = triggers & 0x0f;
	n[2] = y >> 4;
	n[3] = x >> 4;
	n[4] = z >> 4;
	n[5] = ch3 >> 4;
	n[6] = y & 0x0f;
	n[7] = x & 0x0f;
	n[8] = z & 0x0f;
	n[9] = ch3 & 0x0f;
	n[10] = (triggers >> 8) & 0x0f;
	n[11] = 0x0f;
}

static BYTE Cyber_Read(BYTE num)
{
	CyberStick *c = &cyber[num];
	BYTE data = 0x0f, lh = 0, ack = 1;

	if (c->active) {
		const uint64_t now = Joystick_Now();
        const uint64_t half = (uint64_t)CYBER_HALF_STEP_US * clock_num;
		if (now >= c->start) {
			const uint64_t phase = (now - c->start) / half;
			const uint64_t step = phase >> 1;
			if (step >= CYBER_NIBBLES) {
				c->active = 0;		// idle: last nibble, L/H low, ACK high
				data = c->nibble[CYBER_NIBBLES - 1];
			} else {
				lh = (BYTE)(step & 1);
				if (phase & 1) {
					data = c->nibble[step];
					ack = 0;
				} else {
					// L/H has changed; the previous nibble is still on the lines
					data = step ? c->nibble[step - 1] : 0x0f;
				}
			}
		}
	}
	return (BYTE)(0x90 | (ack << 6) | (lh << 5) | (data & 0x0f));
}



void Joystick_Init(void)
{

	joy[0] = 1;  // active only one
	joy[1] = 0;
	JoyKeyState = 0;
	JoyKeyState0 = 0;
	JoyKeyState1 = 0;
	JoyState0[0] = 0xff;
	JoyState0[1] = 0xff;
	JoyState1[0] = 0xff;
	JoyState1[1] = 0xff;
	JoyPortData[0] = 0;
	JoyPortData[1] = 0;
	s_JoyData[0] = 0xff;
	s_JoyData[1] = 0xff;
	s_JoyPendingPress[0] = 0;
	s_JoyPendingPress[1] = 0;
	s_JoyLatchShortPress = TARGET_OS_IPHONE;


}

void Joystick_Cleanup(void)
{
}

BYTE FASTCALL Joystick_Read(BYTE num)
{
	BYTE ret0 = 0xff, ret1 = 0xff, ret;

	if (num <= 1 && cyber[num].enabled) {
		return Cyber_Read(num);
	}

	if (joy[num]) {
		ret0 = JoyState0[num];
		ret1 = JoyState1[num];
	}

	ret = ((~JoyPortData[num])&ret0)|(JoyPortData[num]&ret1);

	return ret;
}


void FASTCALL Joystick_Write(BYTE num, BYTE data)
{
//    printf("Joystick %d:%02x\n", num, data);
	if ( (num==0)||(num==1) ) {
		// CYBER STICK: a falling edge on REQ (pin 8) starts a report
		if (cyber[num].enabled && JoyPortData[num] && !data) {
			Cyber_Latch(num, s_JoyData[num]);
			cyber[num].start = Joystick_Now()
                + (uint64_t)CYBER_START_US * clock_num;
			cyber[num].active = 1;
			cyber[num].requests++;
		}
		JoyPortData[num] = data;
	}
}

void X68000_Joystick_Set(BYTE num, BYTE data)
{
	if ( (num==0)||(num==1) ) {
		// Detect rising edges against the previous active-low state before updating
		// s_JoyData, so already-held directions/buttons are never re-latched.
		BYTE newlyPressed = (BYTE)(data & s_JoyData[num]);
		s_JoyData[num] = (BYTE)~data;   // Neg. Logic
		if (cyber[num].enabled || !s_JoyLatchShortPress) {
			s_JoyPendingPress[num] = 0;
		} else {
			// Latch only newly pressed bits until the next frame so sub-frame taps
			// (e.g. menu navigation on a touch D-pad) are not missed, without
			// delaying the release of already-held directions or buttons.
			if (data & JOY_UP)    s_JoyPendingPress[num] &= (BYTE)~JOY_DOWN;
			if (data & JOY_DOWN)  s_JoyPendingPress[num] &= (BYTE)~JOY_UP;
			if (data & JOY_LEFT)  s_JoyPendingPress[num] &= (BYTE)~JOY_RIGHT;
			if (data & JOY_RIGHT) s_JoyPendingPress[num] &= (BYTE)~JOY_LEFT;
			s_JoyPendingPress[num] |= newlyPressed;
		}
	}
}

void FASTCALL Joystick_Update(void)
{
	for ( int i=0; i<2; ++i ) {
		JoyState0[i] = (BYTE)(s_JoyData[i] & (BYTE)~s_JoyPendingPress[i]);
		s_JoyPendingPress[i] = 0;
		JoyState1[i] = 0xff;    // for MD Pad 6B
	}
}
