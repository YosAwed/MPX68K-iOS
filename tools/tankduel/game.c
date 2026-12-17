/* game.c -- TANK DUEL: a two-player tank game for the X68000.
 *
 * Self-booting (see boot.s); after loading it drives the hardware directly:
 * CRTC 256x256 31kHz, sprites and BG plane 0 (8x8 tiles), joystick ports,
 * YM2151 for sound and the SCC channel A (RS-232C) for the cable match.
 *
 * Cable play is lockstep: each side sends only its joystick byte for every
 * frame, a few frames ahead (INPUT_DELAY), and both run the same
 * deterministic game on the same inputs. Nothing depends on how long the
 * bytes take to arrive, so it works across a real cross cable and across
 * MPX68K's Wi-Fi "cable" alike.
 */
#include "gfx.h"

void *memset(void *d, int c, unsigned long n);

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef signed char s8;
typedef short s16;
typedef long s32;

#define R8(a)  (*(volatile u8 *)(a))
#define R16(a) (*(volatile u16 *)(a))

/* ------------------------------------------------------------------ hw */
#define CRTC(n)       R16(0xe80000 + 2 * (n))
#define VC_R0         R16(0xe82400)
#define VC_R1         R16(0xe82500)
#define VC_R2         R16(0xe82600)
#define PAL(b, i)     R16(0xe82200 + (b) * 32 + (i) * 2)
#define SPR(n, w)     R16(0xeb0000 + (n) * 8 + (w) * 2)
#define BGREG(o)      R16(0xeb0800 + (o))
/* The sprite controller takes word writes: a byte write can land on both
   halves of the word, so PCG data goes out 16 bits at a time. */
#define PCG           ((volatile u16 *)0xeb8000)
#define BGMAP(x, y)   R16(0xebc000 + ((y) * 64 + (x)) * 2)
#define GPIP          R8(0xe88001)
#define JOY1          R8(0xe9a001)
#define JOY2          R8(0xe9a003)
#define SCC_ACTL      R8(0xe98005)
#define SCC_ADAT      R8(0xe98007)
#define SCC_BCTL      R8(0xe98001)
#define OPM_ADDR      R8(0xe90001)
#define OPM_DATA      R8(0xe90003)
#define VECTOR(n)     (*(void (*volatile *)(void))((n) * 4))

/* joystick bits as the game uses them (positive logic) */
#define IN_UP    0x01
#define IN_DOWN  0x02
#define IN_LEFT  0x04
#define IN_RIGHT 0x08
#define IN_A     0x10
#define IN_B     0x20

#define SPR_VR 0x8000
#define SPR_HR 0x4000

extern void scc_isr(void);
extern void ignore_isr(void);

static inline void irq_off(void) { __asm__ volatile("move.w #0x2700,%%sr" ::: "memory"); }
static inline void irq_on(void)  { __asm__ volatile("move.w #0x2400,%%sr" ::: "memory"); }

static void delay(int n)
{
    volatile int i;
    for (i = 0; i < n; i++) { }
}

static u16 rgb(int r, int g, int b)          /* 0..31 each */
{
    return (u16)((g << 11) | (r << 6) | (b << 1));
}

/* ------------------------------------------------------------------ video */
static void video_init(void)
{
    static const u16 crtc[9] = {0x2d, 0x04, 0x06, 0x26, 0x237, 0x05, 0x28, 0x228, 0x1b};
    int i;
    BGREG(0x08) = 0;                         /* sprites/BG off while we set up */
    VC_R2 = 0;
    CRTC(20) = 0x0010;                       /* 256x256, 31kHz, 16 colours */
    for (i = 0; i < 9; i++) CRTC(i) = crtc[i];
    CRTC(20) = 0x0010;
    VC_R0 = 0;
    VC_R1 = 0x06e4;                          /* sprites in front */
    BGREG(0x00) = 0; BGREG(0x02) = 0;        /* BG0 scroll */
    BGREG(0x04) = 0; BGREG(0x06) = 0;
    BGREG(0x0a) = 0xff;                      /* H total (31kHz) */
    BGREG(0x0c) = crtc[2] + 4;               /* H display start */
    BGREG(0x0e) = crtc[6];                   /* V display start */
    BGREG(0x10) = 0x10;                      /* 256x256, 8x8 BG, 31kHz */
    for (i = 0; i < 128; i++) {
        SPR(i, 0) = 0; SPR(i, 1) = 0; SPR(i, 2) = 0; SPR(i, 3) = 0;
    }
}

static void load_patterns(void)
{
    u32 i;
    for (i = 0; i < NUM_SPRITES * 64UL; i++)
        PCG[i] = (u16)(sprite_data[i * 2] << 8) | sprite_data[i * 2 + 1];
    for (i = 0; i < NUM_TILES * 16UL; i++)
        PCG[TILE_BASE * 16UL + i] = (u16)(tile_data[i * 2] << 8) | tile_data[i * 2 + 1];
}

enum { PB_BG = 1, PB_P1 = 2, PB_P2 = 3, PB_FX = 4, PB_BLUE = 5, PB_RED = 6, PB_YELLOW = 7, PB_GREY = 8 };

static void tank_palette(int b, int r, int g, int bl)
{
    PAL(b, 1) = rgb(r * 9 / 20, g * 9 / 20, bl * 9 / 20);
    PAL(b, 2) = rgb(r * 14 / 20, g * 14 / 20, bl * 14 / 20);
    PAL(b, 3) = rgb(r, g, bl);
    PAL(b, 4) = rgb(4, 4, 5);
    PAL(b, 5) = rgb(11, 11, 12);
    PAL(b, 6) = rgb(24, 24, 26);
    PAL(b, 7) = rgb(6, 6, 8);
}

static void text_palette(int b, u16 fg, u16 hi, u16 lo)
{
    int i;
    for (i = 1; i < 16; i++) PAL(b, i) = PAL(PB_BG, i);
    PAL(b, 10) = fg;
    PAL(b, 12) = hi;
    PAL(b, 13) = lo;
}

static void palette_init(void)
{
    PAL(PB_BG, 0) = 0;
    PAL(PB_BG, 1) = rgb(5, 7, 5);       /* floor */
    PAL(PB_BG, 2) = rgb(7, 9, 7);
    PAL(PB_BG, 3) = rgb(23, 24, 26);    /* steel */
    PAL(PB_BG, 4) = rgb(14, 15, 17);
    PAL(PB_BG, 5) = rgb(7, 7, 9);
    PAL(PB_BG, 6) = rgb(27, 15, 9);     /* brick */
    PAL(PB_BG, 7) = rgb(20, 8, 4);
    PAL(PB_BG, 8) = rgb(9, 5, 4);
    PAL(PB_BG, 9) = rgb(2, 2, 5);       /* panel */
    PAL(PB_BG, 10) = rgb(29, 29, 29);   /* text */
    PAL(PB_BG, 11) = rgb(0, 0, 1);      /* shadow */
    PAL(PB_BG, 12) = rgb(31, 31, 31);
    PAL(PB_BG, 13) = rgb(18, 18, 20);
    tank_palette(PB_P1, 8, 16, 31);
    tank_palette(PB_P2, 31, 9, 7);
    PAL(PB_FX, 1) = rgb(31, 31, 31);
    PAL(PB_FX, 2) = rgb(31, 29, 10);
    PAL(PB_FX, 3) = rgb(31, 18, 4);
    PAL(PB_FX, 4) = rgb(25, 6, 3);
    PAL(PB_FX, 5) = rgb(12, 6, 5);
    PAL(PB_FX, 6) = rgb(10, 10, 10);
    text_palette(PB_BLUE, rgb(12, 20, 31), rgb(20, 26, 31), rgb(6, 10, 24));
    text_palette(PB_RED, rgb(31, 12, 10), rgb(31, 22, 20), rgb(22, 5, 4));
    text_palette(PB_YELLOW, rgb(31, 27, 6), rgb(31, 31, 20), rgb(28, 14, 2));
    text_palette(PB_GREY, rgb(16, 16, 18), rgb(22, 22, 24), rgb(10, 10, 12));
}

static void video_on(void)
{
    BGREG(0x08) = 0x0201;                    /* display, BG0 on (map at $EBC000) */
    VC_R2 = 0x0040;                          /* sprite/BG layer on */
}

static void wait_vblank(void);

/* ------------------------------------------------------------------ BG text */
static u16 tile_entry(int tile, int pal) { return (u16)((pal << 8) | tile); }

static int glyph_tile(char c)
{
    int i;
    if (c >= 'a' && c <= 'z') c -= 32;
    for (i = 0; font_order[i]; i++)
        if (font_order[i] == c) return FONT_FIRST + i;
    return FONT_FIRST;                       /* space */
}

static void put_text(int x, int y, const char *s, int pal)
{
    while (*s) {
        if (x >= 0 && x < 32) BGMAP(x, y) = tile_entry(glyph_tile(*s), pal);
        x++; s++;
    }
}

static int text_len(const char *s) { int n = 0; while (s[n]) n++; return n; }

static void put_center(int y, const char *s, int pal) { put_text((32 - text_len(s)) / 2, y, s, pal); }

static void fill_rows(int y0, int y1, int tile, int pal)
{
    int x, y;
    for (y = y0; y <= y1; y++)
        for (x = 0; x < 32; x++) BGMAP(x, y) = tile_entry(tile, pal);
}

static void put_big(int x, int y, const char *s, int pal)
{
    for (; *s; s++, x += 2) {
        int i, k;
        if (*s == ' ') continue;
        for (k = 0; big_order[k] && big_order[k] != *s; k++) { }
        for (i = 0; i < 6; i++)
            BGMAP(x + (i & 1), y + (i >> 1)) = tile_entry(BIG_FIRST + k * 6 + i, pal);
    }
}

static char *fmt_num(char *p, int v)
{
    char tmp[8];
    int n = 0;
    if (v < 0) { *p++ = '-'; v = -v; }
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}

static char *cat(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }

/* ------------------------------------------------------------------ sprites */
#define NSPR 24
static u16 spr_shadow[NSPR][4];

static void spr_set(int n, int x, int y, int pat, int pal, int flags)
{
    spr_shadow[n][0] = (u16)(x + 16 - 8);
    spr_shadow[n][1] = (u16)(y + 16 - 8);
    spr_shadow[n][2] = (u16)(flags | (pal << 8) | pat);
    spr_shadow[n][3] = 3;
}

static void spr_hide(int n) { spr_shadow[n][3] = 0; }
static void spr_clear(void) { int i; for (i = 0; i < NSPR; i++) spr_hide(i); }

static void spr_flush(void)
{
    int i;
    for (i = 0; i < NSPR; i++) {
        SPR(i, 0) = spr_shadow[i][0];
        SPR(i, 1) = spr_shadow[i][1];
        SPR(i, 2) = spr_shadow[i][2];
        SPR(i, 3) = spr_shadow[i][3];
    }
}

/* ------------------------------------------------------------------ input */
static u8 read_joy(int port)
{
    u8 v = (u8)~(port ? JOY2 : JOY1);
    u8 r = (u8)(v & 0x0f);
    if (v & 0x20) r |= IN_A;
    if (v & 0x40) r |= IN_B;
    if ((r & (IN_UP | IN_DOWN)) == (IN_UP | IN_DOWN)) r &= (u8)~(IN_UP | IN_DOWN);
    if ((r & (IN_LEFT | IN_RIGHT)) == (IN_LEFT | IN_RIGHT)) r &= (u8)~(IN_LEFT | IN_RIGHT);
    return r;
}

/* ------------------------------------------------------------------ sound */
static void opm_w(int reg, int val)
{
    int n = 0;
    while ((OPM_DATA & 0x80) && n < 2000) n++;
    OPM_ADDR = (u8)reg;
    n = 0;
    while ((OPM_DATA & 0x80) && n < 2000) n++;
    OPM_DATA = (u8)val;
}

struct sfx { u8 time, kc, step, noise; };
static struct sfx sfx_ch[8];

static void tone_voice(int ch, int tl)
{
    int s;
    opm_w(0x20 + ch, 0xc7);                  /* L+R, algorithm 7 */
    opm_w(0x38 + ch, 0);
    for (s = 0; s < 4; s++) opm_w(0x60 + ch + s * 8, 127);
    opm_w(0x40 + ch, 0x02);                  /* M1: MUL 2 */
    opm_w(0x60 + ch, tl);
    opm_w(0x80 + ch, 0x1f);
    opm_w(0xa0 + ch, 0x0c);
    opm_w(0xc0 + ch, 0x08);
    opm_w(0xe0 + ch, 0x2f);
}

static void sound_init(void)
{
    int i;
    for (i = 0; i < 8; i++) opm_w(0x08, i);  /* key off */
    for (i = 0x20; i < 0x100; i++) opm_w(i, (i >= 0x60 && i < 0x80) ? 127 : 0);
    opm_w(0x0f, 0);
    opm_w(0x18, 0); opm_w(0x19, 0); opm_w(0x1b, 0);
    tone_voice(0, 0x14);
    tone_voice(1, 0x18);
    tone_voice(2, 0x18);
    /* channel 7: noise on C2 */
    opm_w(0x27, 0xc7);
    opm_w(0x60 + 7 + 24, 0x06);
    opm_w(0x80 + 7 + 24, 0x1f);
    opm_w(0xa0 + 7 + 24, 0x08);
    opm_w(0xc0 + 7 + 24, 0x06);
    opm_w(0xe0 + 7 + 24, 0x3f);
    for (i = 0; i < 8; i++) sfx_ch[i].time = 0;
}

static void sfx_tone(int ch, int kc, int step, int time)
{
    sfx_ch[ch].time = (u8)time;
    sfx_ch[ch].kc = (u8)kc;
    sfx_ch[ch].step = (u8)step;
    opm_w(0x08, ch);
    opm_w(0x28 + ch, kc);
    opm_w(0x08, 0x08 | ch);
}

static void sfx_noise(int nfrq, int time)
{
    sfx_ch[7].time = (u8)time;
    sfx_ch[7].noise = (u8)nfrq;
    opm_w(0x08, 7);
    opm_w(0x0f, 0x80 | nfrq);
    opm_w(0x08, 0x40 | 7);
}

enum { SND_SHOT, SND_BOUNCE, SND_BRICK, SND_BOOM, SND_SELECT, SND_GO };
static void sound(int id)
{
    switch (id) {
    case SND_SHOT:   sfx_tone(0, 0x6e, 2, 7); break;
    case SND_BOUNCE: sfx_tone(1, 0x5a, 0, 3); break;
    case SND_BRICK:  sfx_noise(0x16, 6); break;
    case SND_BOOM:   sfx_noise(0x12, 40); break;
    case SND_SELECT: sfx_tone(2, 0x5e, 0, 4); break;
    case SND_GO:     sfx_tone(2, 0x6a, 0, 12); break;
    }
}

static void sound_tick(void)
{
    int ch;
    for (ch = 0; ch < 8; ch++) {
        struct sfx *s = &sfx_ch[ch];
        if (!s->time) continue;
        if (--s->time == 0) {
            opm_w(0x08, ch);
            if (ch == 7) opm_w(0x0f, 0);
            continue;
        }
        if (ch == 7) {
            if (s->noise > 4 && (s->time & 3) == 0) opm_w(0x0f, 0x80 | --s->noise);
        } else if (s->step) {
            int kc = s->kc, note = kc & 15, oct = kc >> 4, k;
            for (k = 0; k < s->step; k++) {
                if (note == 0) { if (oct) { oct--; note = 14; } }
                else { note--; if ((note & 3) == 3) note--; }
            }
            s->kc = (u8)((oct << 4) | note);
            opm_w(0x28 + ch, s->kc);
        }
    }
}

/* ------------------------------------------------------------------ RS-232C */
volatile u8 rx_buf[256];
volatile u8 rx_head;
static u8 rx_tail;
static u8 tx_buf[256];
static u8 tx_head, tx_tail;

static void scc_wr(int reg, int val)
{
    SCC_ACTL = (u8)reg; delay(2);
    SCC_ACTL = (u8)val; delay(2);
}

static void scc_init(void)
{
    int v;
    irq_off();
    (void)SCC_ACTL; delay(2);               /* register pointer to 0 */
    (void)SCC_BCTL; delay(2);
    SCC_BCTL = 1; delay(2); SCC_BCTL = 0; delay(2);  /* mouse channel: no interrupts */
    scc_wr(9, 0x80);                         /* reset channel A */
    delay(20);
    scc_wr(4, 0x44);                         /* x16 clock, 1 stop bit, no parity */
    scc_wr(3, 0xc0);                         /* Rx 8 bits */
    scc_wr(5, 0xe2);                         /* DTR, Tx 8 bits, RTS */
    scc_wr(11, 0x50);                        /* Rx/Tx clock = baud rate generator */
    scc_wr(12, 3);                           /* 5MHz / (2 * 16 * (3 + 2)) = 31250 bps */
    scc_wr(13, 0);
    scc_wr(14, 0x02);                        /* BRG source = PCLK */
    scc_wr(14, 0x03);                        /* BRG on */
    scc_wr(3, 0xc1);                         /* Rx on */
    scc_wr(5, 0xea);                         /* Tx on */
    scc_wr(15, 0x00);
    scc_wr(0, 0x10); scc_wr(0, 0x10);        /* reset ext/status */
    SCC_ACTL = 0x30; delay(2);               /* error reset */
    while (SCC_ACTL & 1) { v = SCC_ADAT; (void)v; delay(2); }
    for (v = 0x50; v < 0x60; v++) VECTOR(v) = scc_isr;
    scc_wr(1, 0x10);                         /* Rx interrupt on every character */
    scc_wr(2, 0x50);                         /* vector base */
    scc_wr(9, 0x09);                         /* master interrupt enable, status in vector */
    rx_tail = rx_head;
    tx_head = tx_tail = 0;
    irq_on();
}

static void scc_pump(void)
{
    while (tx_head != tx_tail && (SCC_ACTL & 0x04)) {
        delay(1);
        SCC_ADAT = tx_buf[tx_tail++];
        delay(1);
    }
}

static int scc_cable(void) { return (SCC_ACTL & 0x20) != 0; }   /* CTS: the other end's RTS */

static void tx(u8 b) { if ((u8)(tx_head + 1) != tx_tail) tx_buf[tx_head++] = b; }

static int rx_get(void)
{
    u8 b;
    if (rx_tail == rx_head) return -1;
    b = rx_buf[rx_tail++];
    return b;
}

/* ------------------------------------------------------------------ frame */
static u32 vblanks;

static void wait_vblank(void)
{
    int guard = 0;
    while (!(GPIP & 0x10) && ++guard < 30000) scc_pump();
    guard = 0;
    while ((GPIP & 0x10) && ++guard < 30000) scc_pump();
    vblanks++;
}

/* ------------------------------------------------------------------ game state */
#define MAP_W 32
#define MAP_H 30
#define FIELD_Y 2               /* first BG row of the arena */
#define SUB 16                  /* sub-pixel units per pixel */
#define MAXB 3
#define NFX 8
#define WIN_SCORE 3
#define TANK_HALF 6             /* collision half size, pixels */

enum { PH_READY, PH_PLAY, PH_ROUNDEND, PH_MATCHEND, PH_QUIT };

typedef struct { s16 x, y; u8 dir, alive, cool, anim, prev, holdb; } Tank;
typedef struct { s16 x, y, vx, vy; u8 on, owner, bounces, age; } Bullet;
typedef struct { s16 x, y; u8 kind, t; } Fx;

typedef struct {
    Tank t[2];
    Bullet b[2 * MAXB];
    Fx fx[NFX];
    u8 map[MAP_H][MAP_W];
    u8 score[2];
    u8 round, phase, mapidx, winner;   /* winner: 0/1, 2 draw */
    u16 timer;
    u32 rng;
    u16 matchseed;
} State;

static State S;

static const s8 dir_dx[8] = {0, 14, 20, 14, 0, -14, -20, -14};
static const s8 dir_dy[8] = {-20, -14, 0, 14, 20, 14, 0, -14};
static const s8 bul_dx[8] = {0, 34, 48, 34, 0, -34, -48, -34};
static const s8 bul_dy[8] = {-48, -34, 0, 34, 48, 34, 0, -34};
/* stick bits (U D L R) to direction */
static const s8 stick_dir[16] = {-1, 0, 4, -1, 6, 7, 5, -1, 2, 1, 3, -1, -1, -1, -1, -1};

static u16 rnd(void)
{
    S.rng = S.rng * 1103515245UL + 12345UL;
    return (u16)(S.rng >> 16);
}

/* BG updates found by the simulation, written out during vblank */
static u8 dirty_x[64], dirty_y[64];
static int ndirty;
static void mark_dirty(int x, int y) { if (ndirty < 64) { dirty_x[ndirty] = (u8)x; dirty_y[ndirty] = (u8)y; ndirty++; } }

static int map_tile(int c)
{
    switch (c) {
    case '#': return T_STEEL;
    case 'B': return T_BRICK;
    case 'r': return T_RUBBLE;
    default:  return T_FLOOR;
    }
}

static void draw_map_cell(int x, int y)
{
    BGMAP(x, y + FIELD_Y) = tile_entry(map_tile(S.map[y][x]), PB_BG);
}

static void draw_map_rows(int y0, int y1)
{
    int x, y;
    for (y = y0; y <= y1; y++)
        for (x = 0; x < MAP_W; x++) draw_map_cell(x, y);
}

static int solid_at(int px, int py)            /* field pixel coordinates */
{
    int c;
    if (px < 0 || py < 0 || px >= MAP_W * 8 || py >= MAP_H * 8) return 1;
    c = S.map[py >> 3][px >> 3];
    return c == '#' || c == 'B';
}

static int tank_blocked(int self, int x, int y)  /* x, y: centre in SUB units */
{
    int px = x / SUB, py = y / SUB;
    int x0 = px - TANK_HALF, x1 = px + TANK_HALF - 1;
    int y0 = py - TANK_HALF, y1 = py + TANK_HALF - 1;
    const Tank *o = &S.t[self ^ 1];
    int dx, dy;
    if (solid_at(x0, y0) || solid_at(x1, y0) || solid_at(x0, y1) || solid_at(x1, y1)) return 1;
    if (solid_at(px, y0) || solid_at(px, y1) || solid_at(x0, py) || solid_at(x1, py)) return 1;
    if (o->alive) {
        dx = px - o->x / SUB; dy = py - o->y / SUB;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (dx < TANK_HALF * 2 && dy < TANK_HALF * 2) return 1;
    }
    return 0;
}

static void fx_add(int x, int y, int kind)
{
    int i;
    for (i = 0; i < NFX; i++)
        if (!S.fx[i].t) {
            S.fx[i].x = (s16)x; S.fx[i].y = (s16)y; S.fx[i].kind = (u8)kind; S.fx[i].t = 1;
            return;
        }
}

static void round_start(void)
{
    int x, y, i;
    const char (*m)[33] = map_data[S.mapidx];
    for (y = 0; y < MAP_H; y++)
        for (x = 0; x < MAP_W; x++) {
            char c = m[y][x];
            if (c == '1') {
                S.t[0].x = (s16)((x + 1) * 8 * SUB);
                S.t[0].y = (s16)((y + 1) * 8 * SUB);
                c = '.';
            }
            S.map[y][x] = (u8)c;
        }
    S.t[1].x = (s16)(MAP_W * 8 * SUB - S.t[0].x);
    S.t[1].y = (s16)(MAP_H * 8 * SUB - S.t[0].y);
    for (i = 0; i < 2; i++) {
        S.t[i].dir = (u8)(i ? 4 : 0);
        S.t[i].alive = 1;
        S.t[i].cool = 0;
        S.t[i].anim = 0;
    }
    for (i = 0; i < 2 * MAXB; i++) S.b[i].on = 0;
    for (i = 0; i < NFX; i++) S.fx[i].t = 0;
    S.phase = PH_READY;
    S.timer = 0;
}

static void match_start(u32 seed)
{
    memset(&S, 0, sizeof S);
    S.rng = seed | 1;
    S.matchseed = (u16)seed;
    S.round = 1;
    S.mapidx = (u8)(seed % NUM_MAPS);
    round_start();
}

static void fire(int i)
{
    Tank *t = &S.t[i];
    int k, n = 0, slot = -1;
    for (k = 0; k < MAXB; k++) {
        if (S.b[i * MAXB + k].on) n++;
        else if (slot < 0) slot = k;
    }
    if (slot < 0 || n >= 2) return;
    {
        Bullet *b = &S.b[i * MAXB + slot];
        b->x = (s16)(t->x + dir_dx[t->dir] * 5 / 10 * SUB / 2);
        b->y = (s16)(t->y + dir_dy[t->dir] * 5 / 10 * SUB / 2);
        b->vx = bul_dx[t->dir];
        b->vy = bul_dy[t->dir];
        b->on = 1; b->owner = (u8)i; b->bounces = 0; b->age = 0;
    }
    t->cool = 12;
    sound(SND_SHOT);
}

/* moves one axis; returns 0 if the bullet is gone */
static int bullet_axis(Bullet *b, int axis)
{
    int px, py, tx, ty;
    if (axis == 0) b->x += b->vx; else b->y += b->vy;
    px = b->x / SUB; py = b->y / SUB;
    if (!solid_at(px, py)) return 1;
    if (px < 0 || py < 0 || px >= MAP_W * 8 || py >= MAP_H * 8) { b->on = 0; return 0; }
    tx = px >> 3; ty = py >> 3;
    if (S.map[ty][tx] == 'B') {
        S.map[ty][tx] = 'r';
        mark_dirty(tx, ty);
        fx_add(b->x, b->y, 1);
        sound(SND_BRICK);
        b->on = 0;
        return 0;
    }
    if (b->bounces >= 1) {
        fx_add(b->x, b->y, 1);
        b->on = 0;
        return 0;
    }
    b->bounces++;
    sound(SND_BOUNCE);
    if (axis == 0) { b->x -= b->vx; b->vx = (s16)-b->vx; }
    else { b->y -= b->vy; b->vy = (s16)-b->vy; }
    return 1;
}

static int absi(int v) { return v < 0 ? -v : v; }

static void step_play(const u8 in[2])
{
    int i, k, j;
    for (i = 0; i < 2; i++) {
        Tank *t = &S.t[i];
        int d;
        if (!t->alive) continue;
        d = stick_dir[in[i] & 15];
        if (t->cool) t->cool--;
        if (d >= 0) {
            int nx, ny;
            t->dir = (u8)d;
            nx = t->x + dir_dx[d];
            if (!tank_blocked(i, nx, t->y)) t->x = (s16)nx;
            ny = t->y + dir_dy[d];
            if (!tank_blocked(i, t->x, ny)) t->y = (s16)ny;
            t->anim++;
        }
        if ((in[i] & IN_A) && !(t->prev & IN_A) && !t->cool) fire(i);
    }
    for (k = 0; k < 2 * MAXB; k++) {
        Bullet *b = &S.b[k];
        if (!b->on) continue;
        if (++b->age > 200) { b->on = 0; continue; }
        if (!bullet_axis(b, 0)) continue;
        if (!bullet_axis(b, 1)) continue;
        for (i = 0; i < 2; i++) {
            Tank *t = &S.t[i];
            if (!t->alive || (i == b->owner && b->bounces == 0)) continue;
            if (absi(b->x - t->x) < 7 * SUB && absi(b->y - t->y) < 7 * SUB) {
                t->alive = 0;
                b->on = 0;
                fx_add(t->x, t->y, 0);
                sound(SND_BOOM);
                break;
            }
        }
    }
    for (k = 0; k < 2 * MAXB; k++)
        for (j = k + 1; j < 2 * MAXB; j++) {
            Bullet *a = &S.b[k], *b = &S.b[j];
            if (a->on && b->on && absi(a->x - b->x) < 4 * SUB && absi(a->y - b->y) < 4 * SUB) {
                a->on = b->on = 0;
                fx_add((a->x + b->x) / 2, (a->y + b->y) / 2, 1);
            }
        }
    if (!S.t[0].alive || !S.t[1].alive) {
        if (!S.t[0].alive && !S.t[1].alive) S.winner = 2;
        else S.winner = (u8)(S.t[0].alive ? 0 : 1);
        if (S.winner < 2) S.score[S.winner]++;
        S.phase = PH_ROUNDEND;
        S.timer = 0;
    }
}

/* One frame of the whole game; in[] are both players' inputs. */
static void step(const u8 in[2])
{
    int i;
    for (i = 0; i < 2; i++) {
        if (in[i] & IN_B) { if (S.t[i].holdb < 255) S.t[i].holdb++; }
        else S.t[i].holdb = 0;
    }
    S.timer++;
    switch (S.phase) {
    case PH_READY:
        if (S.timer >= 100) { S.phase = PH_PLAY; S.timer = 0; }
        break;
    case PH_PLAY:
        step_play(in);
        break;
    case PH_ROUNDEND:
        if (S.timer >= 110) {
            if (S.score[0] >= WIN_SCORE || S.score[1] >= WIN_SCORE) {
                S.phase = PH_MATCHEND;
                S.timer = 0;
            } else {
                S.round++;
                S.mapidx = (u8)((S.mapidx + 1) % NUM_MAPS);
                round_start();
            }
        }
        break;
    case PH_MATCHEND:
        if (S.timer > 60)
            for (i = 0; i < 2; i++)
                if ((in[i] & IN_A) && !(S.t[i].prev & IN_A)) {
                    match_start(S.rng);
                    return;
                }
        break;
    }
    for (i = 0; i < NFX; i++)
        if (S.fx[i].t && ++S.fx[i].t > (S.fx[i].kind ? 8 : 30)) S.fx[i].t = 0;
    for (i = 0; i < 2; i++) {
        S.t[i].prev = in[i];
        if (S.t[i].holdb >= 120) S.phase = PH_QUIT;
    }
}

static u32 state_hash(void)
{
    const u8 *p = (const u8 *)&S;
    u32 h = 0x12345678UL;
    unsigned i;
    for (i = 0; i < sizeof S; i++) h = ((h << 5) | (h >> 27)) ^ p[i];
    return h;
}

/* ------------------------------------------------------------------ drawing */
enum { MODE_CABLE, MODE_CPU, MODE_2P };
static int play_mode, local_side;
static u8 shown_phase = 255, shown_round, shown_score[2];
static int msg_shown;

static void hud_draw(void)
{
    char buf[40], *p;
    const char *l1 = "", *l2 = "";
    fill_rows(0, 1, T_PANEL, PB_BG);
    if (play_mode == MODE_CABLE) { l1 = local_side == 0 ? "YOU" : "RIVAL"; l2 = local_side == 1 ? "YOU" : "RIVAL"; }
    else if (play_mode == MODE_CPU) { l1 = "YOU"; l2 = "CPU"; }
    else { l1 = "JOY1"; l2 = "JOY2"; }
    put_text(1, 0, "P1", PB_BLUE); put_text(4, 0, l1, PB_GREY);
    put_text(28 - text_len(l2), 0, l2, PB_GREY); put_text(29, 0, "P2", PB_RED);
    p = cat(buf, "ROUND "); fmt_num(p, S.round);
    put_center(0, buf, PB_YELLOW);
    p = cat(buf, "WINS "); fmt_num(p, S.score[0]);
    put_text(1, 1, buf, PB_BLUE);
    p = cat(buf, "WINS "); fmt_num(p, S.score[1]);
    put_text(25, 1, buf, PB_RED);
    put_center(1, map_names[S.mapidx], PB_GREY);
}

static void msg_box(const char *a, int pa, const char *b, int pb)
{
    fill_rows(FIELD_Y + 12, FIELD_Y + 17, T_PANEL, PB_BG);
    put_center(FIELD_Y + 13, a, pa);
    if (b) put_center(FIELD_Y + 15, b, pb);
    msg_shown = 1;
}

static void msg_clear(void)
{
    if (msg_shown) draw_map_rows(12, 17);
    msg_shown = 0;
}

static int status_line_shown;
static void status_line(const char *s)
{
    if (s) { fill_rows(31, 31, T_PANEL, PB_BG); put_center(31, s, PB_YELLOW); status_line_shown = 1; }
    else if (status_line_shown) { draw_map_rows(29, 29); status_line_shown = 0; }
}

/* draws what changed in the state since the last call (called right after vblank) */
static void draw_state(void)
{
    int i, n;
    char buf[40];
    if (shown_phase != S.phase || shown_round != S.round) {
        int newround = shown_round != S.round || shown_phase == 255 || (shown_phase == PH_MATCHEND && S.phase == PH_READY);
        if (newround) { draw_map_rows(0, MAP_H - 1); msg_shown = 0; status_line_shown = 0; ndirty = 0; }
        if (S.phase == PH_READY) {
            char *p = cat(buf, "ROUND "); fmt_num(p, S.round);
            msg_box(buf, PB_YELLOW, "READY", PB_BG);
        } else if (S.phase == PH_PLAY) {
            msg_clear();
            sound(SND_GO);
        } else if (S.phase == PH_ROUNDEND) {
            if (S.winner == 2) msg_box("DRAW", PB_BG, 0, 0);
            else msg_box(S.winner ? "P2 SCORES" : "P1 SCORES", S.winner ? PB_RED : PB_BLUE, 0, 0);
        } else if (S.phase == PH_MATCHEND) {
            const char *w = S.winner ? "P2 WINS THE MATCH!" : "P1 WINS THE MATCH!";
            msg_box(w, S.winner ? PB_RED : PB_BLUE, "A: REMATCH  HOLD B: QUIT", PB_GREY);
        }
        shown_phase = S.phase;
        shown_round = S.round;
        shown_score[0] = 255;
    }
    if (shown_score[0] != S.score[0] || shown_score[1] != S.score[1]) {
        hud_draw();
        shown_score[0] = S.score[0]; shown_score[1] = S.score[1];
    }
    for (i = 0; i < ndirty; i++) draw_map_cell(dirty_x[i], dirty_y[i]);
    ndirty = 0;

    spr_clear();
    n = 0;
    for (i = 0; i < NFX; i++) {                       /* effects on top */
        const Fx *f = &S.fx[i];
        int pat;
        if (!f->t) continue;
        if (f->kind) pat = SP_SPARK;
        else pat = f->t < 4 ? SP_EXPL0 : f->t < 8 ? SP_EXPL1 : f->t < 14 ? SP_EXPL2 : f->t < 21 ? SP_EXPL3 : SP_EXPL4;
        spr_set(n++, f->x / SUB, f->y / SUB + FIELD_Y * 8, pat, PB_FX, 0);
    }
    n = 8;
    if (S.phase == PH_READY && play_mode != MODE_2P && (S.timer & 16)) {
        const Tank *t = &S.t[play_mode == MODE_CABLE ? local_side : 0];
        spr_set(n++, t->x / SUB, t->y / SUB + FIELD_Y * 8 - 14, SP_ARROW, PB_YELLOW, 0);
    }
    n = 9;
    for (i = 0; i < 2; i++) {
        static const u8 base[8] = {0, 2, 1, 2, 0, 2, 1, 2};
        static const u16 flip[8] = {0, 0, 0, SPR_VR, SPR_VR, SPR_VR | SPR_HR, SPR_HR, SPR_HR};
        const Tank *t = &S.t[i];
        if (!t->alive) { n++; continue; }
        spr_set(n++, t->x / SUB, t->y / SUB + FIELD_Y * 8,
                SP_TANK_UP0 + base[t->dir] + ((t->anim >> 2) & 1) * 3, i ? PB_P2 : PB_P1, flip[t->dir]);
    }
    for (i = 0; i < 2 * MAXB; i++) {
        const Bullet *b = &S.b[i];
        if (b->on) spr_set(n, b->x / SUB, b->y / SUB + FIELD_Y * 8, SP_BULLET, PB_FX, 0);
        n++;
    }
}

/* ------------------------------------------------------------------ CPU player */
static u8 ai_dist[MAP_H][MAP_W];
static u8 ai_q[MAP_H * MAP_W * 2];
static int ai_timer, ai_stuck, ai_wander, ai_wdir;
static s16 ai_lx, ai_ly;

static int ai_cell_ok(int x, int y)
{
    int i, j;
    if (x < 0 || y < 0 || x >= MAP_W - 1 || y >= MAP_H - 1) return 0;
    for (j = 0; j < 2; j++)
        for (i = 0; i < 2; i++)
            if (S.map[y + j][x + i] == '#') return 0;
    return 1;
}

static void ai_bfs(int tx, int ty)
{
    int h = 0, t = 0, x, y;
    for (y = 0; y < MAP_H; y++) for (x = 0; x < MAP_W; x++) ai_dist[y][x] = 255;
    if (!ai_cell_ok(tx, ty)) return;
    ai_dist[ty][tx] = 0;
    ai_q[t++] = (u8)tx; ai_q[t++] = (u8)ty;
    while (h < t) {
        int cx = ai_q[h++], cy = ai_q[h++], d = ai_dist[cy][cx], k;
        static const s8 nx[4] = {1, -1, 0, 0}, ny[4] = {0, 0, 1, -1};
        if (d >= 250) continue;
        for (k = 0; k < 4; k++) {
            int ax = cx + nx[k], ay = cy + ny[k];
            if (ai_cell_ok(ax, ay) && ai_dist[ay][ax] == 255) {
                ai_dist[ay][ax] = (u8)(d + 1 + (S.map[ay][ax] == 'B' || S.map[ay + 1][ax + 1] == 'B' ? 3 : 0));
                ai_q[t++] = (u8)ax; ai_q[t++] = (u8)ay;
            }
        }
    }
}

static int ai_clear_line(int x0, int y0, int x1, int y1)  /* pixels */
{
    int dx = x1 - x0, dy = y1 - y0, n = (absi(dx) > absi(dy) ? absi(dx) : absi(dy)) / 4, i;
    for (i = 1; i < n; i++)
        if (solid_at(x0 + dx * i / n, y0 + dy * i / n)) return 0;
    return 1;
}

static u8 dir_to_stick(int d)
{
    static const u8 s[8] = {IN_UP, IN_UP | IN_RIGHT, IN_RIGHT, IN_DOWN | IN_RIGHT, IN_DOWN, IN_DOWN | IN_LEFT, IN_LEFT, IN_UP | IN_LEFT};
    return s[d & 7];
}

static u8 ai_input(int me)
{
    const Tank *t = &S.t[me], *o = &S.t[me ^ 1];
    int px = t->x / SUB, py = t->y / SUB, ox = o->x / SUB, oy = o->y / SUB;
    int dx = ox - px, dy = oy - py, d = -1, out = 0;
    if (S.phase != PH_PLAY || !t->alive) return (S.phase == PH_MATCHEND && (S.timer & 64)) ? 0 : 0;
    if (--ai_timer <= 0) {
        ai_bfs((ox - 8 + 4) / 8, (oy - 8 + 4) / 8);
        ai_timer = 20;
    }
    if (absi(px - ai_lx) + absi(py - ai_ly) < 1) ai_stuck++; else ai_stuck = 0;
    ai_lx = (s16)px; ai_ly = (s16)py;
    /* line of fire */
    if (o->alive) {
        if (absi(dx) < 5) d = dy < 0 ? 0 : 4;
        else if (absi(dy) < 5) d = dx < 0 ? 6 : 2;
        else if (absi(absi(dx) - absi(dy)) < 6) d = dx > 0 ? (dy < 0 ? 1 : 3) : (dy < 0 ? 7 : 5);
        if (d >= 0 && ai_clear_line(px, py, ox, oy)) {
            if (t->dir != d) return dir_to_stick(d);
            if (!t->cool && (rnd() & 3) == 0) return IN_A;
            return 0;
        }
    }
    if (ai_wander > 0) {
        ai_wander--;
        out = dir_to_stick(ai_wdir);
        if ((ai_wander & 15) == 0) out |= IN_A;
        return (u8)out;
    }
    if (ai_stuck > 25) {
        ai_stuck = 0;
        ai_wander = 20 + (rnd() & 15);
        ai_wdir = rnd() & 7;
        return IN_A;
    }
    {
        int cx = (px - 8 + 4) / 8, cy = (py - 8 + 4) / 8, best = 255, bx = cx, by = cy, k;
        static const s8 nx[8] = {1, -1, 0, 0, 1, 1, -1, -1}, ny[8] = {0, 0, 1, -1, 1, -1, 1, -1};
        if (cx >= 0 && cy >= 0 && cx < MAP_W && cy < MAP_H) best = ai_dist[cy][cx];
        for (k = 0; k < 8; k++) {
            int ax = cx + nx[k], ay = cy + ny[k];
            if (ax < 0 || ay < 0 || ax >= MAP_W || ay >= MAP_H) continue;
            if (k >= 4 && (!ai_cell_ok(cx + nx[k], cy) || !ai_cell_ok(cx, cy + ny[k]))) continue;
            if (ai_dist[ay][ax] < best) { best = ai_dist[ay][ax]; bx = ax; by = ay; }
        }
        {
            int gx = (bx + 1) * 8 - px, gy = (by + 1) * 8 - py;
            if (gy < -1) out |= IN_UP; else if (gy > 1) out |= IN_DOWN;
            if (gx < -1) out |= IN_LEFT; else if (gx > 1) out |= IN_RIGHT;
        }
        /* a brick ahead: shoot it */
        if (t->cool == 0) {
            int fx = px + dir_dx[t->dir] / 2, fy = py + dir_dy[t->dir] / 2;
            if (fx >= 0 && fy >= 0 && fx < MAP_W * 8 && fy < MAP_H * 8 && S.map[fy >> 3][fx >> 3] == 'B') out |= IN_A;
        }
    }
    return (u8)out;
}

/* ------------------------------------------------------------------ debug block */
/* Read by the test harness (tools/tankduel/README.md). */
struct {
    u32 magic, frame, hash, mode, phase, stall, net, extra;
} dbg = {0x54414e4bUL, 0, 0, 0, 0, 0, 0, 0};

/* ------------------------------------------------------------------ local play */
static void play_local(int mode)
{
    u8 in[2];
    play_mode = mode;
    local_side = 0;
    match_start(vblanks * 2654435761UL);
    shown_phase = 255;
    ai_timer = 0; ai_stuck = 0; ai_wander = 0;
    spr_clear();
    for (;;) {
        wait_vblank();
        spr_flush();
        draw_state();
        sound_tick();
        in[0] = read_joy(0);
        in[1] = mode == MODE_2P ? read_joy(1) : ai_input(1);
        step(in);
        dbg.frame++; dbg.phase = S.phase; dbg.mode = (u32)mode;
        if (S.phase == PH_QUIT) break;
    }
}

/* ------------------------------------------------------------------ cable play */
#define INPUT_DELAY 4
#define PROTO 1
enum { T_HELLO = 1, T_READY = 2, T_CHECK = 3, T_BYE = 4 };

static u32 my_nonce, peer_nonce;
static int have_peer, peer_ready, peer_bye, peer_restart;
static u8 rin[64], lin[64];
static u32 rnext;                  /* next remote frame expected */
static u32 sim_frame, lsent;
static u32 my_hash[4], peer_hash[4];
static u8 my_hash_ok[4], peer_hash_ok[4];
static int desync;
static int quiet;                  /* frames since the last byte from the peer */

/* parser state */
static int pk_type = -1, pk_need, pk_got;
static u8 pk[16];

static void send_input(u32 f, u8 v)
{
    tx((u8)(0xc0 | (f & 0x3f)));
    tx((u8)(v & 0x3f));
}

static void send_ctl(int type, const u8 *p, int n)
{
    int i;
    tx((u8)(0x80 | type));
    for (i = 0; i < n; i++) tx((u8)(p[i] & 0x3f));
}

static void put24(u8 *p, u32 v) { p[0] = (u8)(v >> 18); p[1] = (u8)(v >> 12); p[2] = (u8)(v >> 6); p[3] = (u8)v; }
static u32 get24(const u8 *p) { return ((u32)(p[0] & 63) << 18) | ((u32)(p[1] & 63) << 12) | ((u32)(p[2] & 63) << 6) | (p[3] & 63); }

static void send_hello(void) { u8 p[5]; p[0] = PROTO; put24(p + 1, my_nonce); send_ctl(T_HELLO, p, 5); }
static void send_ready(void) { u8 p[8]; put24(p, my_nonce); put24(p + 4, peer_nonce); send_ctl(T_READY, p, 8); }

static void new_session_buffers(void)
{
    int i;
    rnext = INPUT_DELAY;
    for (i = 0; i < 64; i++) rin[i] = lin[i] = 0;
    for (i = 0; i < 4; i++) my_hash_ok[i] = peer_hash_ok[i] = 0;
    desync = 0;
}

static void check_hash(int slot)
{
    if (my_hash_ok[slot] && peer_hash_ok[slot]) {
        if ((my_hash[slot] & 0x3ffff) != peer_hash[slot]) desync = 1;
        my_hash_ok[slot] = peer_hash_ok[slot] = 0;
    }
}

/* A HELLO or READY names the sender: a new name means a new session. */
static void adopt_peer(u32 n)
{
    if (have_peer && n == peer_nonce) return;
    if (have_peer && peer_ready) peer_restart = 1;
    peer_nonce = n;
    have_peer = 1;
    peer_ready = 0;
    new_session_buffers();
}

static void packet(int type, const u8 *p)
{
    switch (type) {
    case T_HELLO: {
        u32 n = get24(p + 1);
        if (p[0] != PROTO) break;
        if (n == my_nonce) { my_nonce = (my_nonce * 69069UL + vblanks) & 0xffffff; break; }
        adopt_peer(n);
        break;
    }
    case T_READY: {
        u32 n = get24(p);
        if (n == my_nonce) break;
        /* READY(sender, receiver): the sender may have skipped HELLO because it heard ours first */
        if (get24(p + 4) != my_nonce) { adopt_peer(n); break; }
        adopt_peer(n);
        peer_ready = 1;
        break;
    }
    case T_CHECK: {
        int slot = p[0] & 3;
        peer_hash[slot] = get24(p + 1) & 0x3ffff;
        peer_hash_ok[slot] = 1;
        check_hash(slot);
        break;
    }
    case T_BYE:
        if (have_peer && peer_ready) peer_bye = 1;
        break;
    }
}

static void net_poll(void)
{
    int c;
    while ((c = rx_get()) >= 0) {
        quiet = 0;
        if (c & 0x80) {
            if ((c & 0xc0) == 0xc0) { pk_type = 0x40; pk_need = 1; pk_got = 0; pk[15] = (u8)(c & 0x3f); }
            else {
                static const u8 len[5] = {0, 5, 8, 5, 0};
                int t = c & 0x3f;
                pk_type = t; pk_got = 0;
                pk_need = t < 5 ? len[t] : 0;
                if (t >= 5) pk_type = -1;
            }
            if (pk_type >= 0 && pk_need == 0) { packet(pk_type, pk); pk_type = -1; }
            continue;
        }
        if (pk_type < 0) continue;
        pk[pk_got++] = (u8)c;
        if (pk_got < pk_need) continue;
        if (pk_type == 0x40) {
            /* input for frame rnext; the 6-bit tag must match */
            if ((rnext & 0x3f) == pk[15] && have_peer) {
                rin[rnext & 63] = pk[0];
                rnext++;
            }
        } else {
            packet(pk_type, pk);
        }
        pk_type = -1;
    }
}

/* returns 1 when a match can start, 0 when cancelled */
static int net_connect(void)
{
    int t = 0, wasready = 0;
    have_peer = peer_ready = peer_bye = peer_restart = 0;
    my_nonce = (vblanks * 40503UL + 0x5a5a5UL + (u32)read_joy(0) * 777UL) & 0xffffff;
    if (!my_nonce) my_nonce = 1;
    new_session_buffers();
    spr_clear();
    fill_rows(0, 31, T_PANEL, PB_BG);
    put_center(4, "VS CABLE", PB_YELLOW);
    put_center(7, "RS-232C 31250 BPS 8N1", PB_GREY);
    put_center(24, "MPX68K: DISK MENU > RS-232C", PB_GREY);
    put_center(25, "> CROSS CABLE ON BOTH", PB_GREY);
    put_center(28, "B: CANCEL", PB_GREY);
    for (;;) {
        u8 j;
        wait_vblank();
        spr_flush();
        sound_tick();
        net_poll();
        j = read_joy(0);
        if (j & IN_B) { send_ctl(T_BYE, 0, 0); return 0; }
        if ((t % 15) == 0) { if (have_peer) send_ready(); else send_hello(); }
        if (have_peer && !wasready) { send_ready(); wasready = 1; }
        if (have_peer && peer_ready) { send_ready(); return 1; }
        put_center(12, scc_cable() ? "  CABLE: CONNECTED  " : "CABLE: NOT CONNECTED", scc_cable() ? PB_BLUE : PB_RED);
        put_center(15, have_peer ? "  FOUND THE RIVAL!  " : ((t >> 5) & 1) ? "WAITING FOR RIVAL..." : "WAITING FOR RIVAL   ", PB_BG);
        put_center(18, "START TANK DUEL AND", PB_GREY);
        put_center(19, "CHOOSE VS CABLE THERE TOO", PB_GREY);
        t++;
        dbg.net = (u32)(have_peer | (peer_ready << 1) | (scc_cable() << 2));
    }
}

static void net_message(const char *a, const char *b)
{
    int t;
    spr_clear();
    fill_rows(0, 31, T_PANEL, PB_BG);
    put_center(13, a, PB_RED);
    if (b) put_center(15, b, PB_GREY);
    for (t = 0; t < 150; t++) { wait_vblank(); spr_flush(); sound_tick(); net_poll(); }
}

static void play_cable(void)
{
    u8 in[2];
    int stall = 0;
    if (!net_connect()) return;
    play_mode = MODE_CABLE;
    local_side = my_nonce > peer_nonce ? 0 : 1;
    match_start((my_nonce ^ peer_nonce) * 2654435761UL);
    shown_phase = 255;
    sim_frame = 0;
    lsent = INPUT_DELAY - 1;
    quiet = 0;
    peer_bye = peer_restart = 0;
    spr_clear();
    fill_rows(0, 31, T_PANEL, PB_BG);
    for (;;) {
        wait_vblank();
        spr_flush();
        sound_tick();
        net_poll();
        if (lsent < sim_frame + INPUT_DELAY) {
            u8 v = read_joy(0);
            lsent++;
            lin[lsent & 63] = v;
            send_input(lsent, v);
        }
        if (rnext > sim_frame) {
            in[local_side] = lin[sim_frame & 63];
            in[local_side ^ 1] = rin[sim_frame & 63];
            step(in);
            draw_state();
            sim_frame++;
            if ((sim_frame & 63) == 0) {
                int slot = (int)(sim_frame >> 6) & 3;
                u8 p[5];
                my_hash[slot] = state_hash();
                my_hash_ok[slot] = 1;
                p[0] = (u8)slot;
                put24(p + 1, my_hash[slot] & 0x3ffff);
                send_ctl(T_CHECK, p, 5);
                check_hash(slot);
            }
            if (stall > 20) status_line(0);
            stall = 0;
        } else {
            stall++;
            quiet++;
            if (stall == 20) status_line("WAITING FOR RIVAL...");
        }
        dbg.frame = sim_frame; dbg.phase = S.phase; dbg.mode = MODE_CABLE; dbg.stall = (u32)stall;
        dbg.net = (u32)(local_side | (desync << 4));
        if ((sim_frame & 63) == 1) dbg.hash = my_hash[(sim_frame >> 6) & 3];
        if (S.phase == PH_QUIT) { send_ctl(T_BYE, 0, 0); break; }
        if (desync) { net_message("OUT OF SYNC", "THE GAMES DIFFER: MATCH STOPPED"); send_ctl(T_BYE, 0, 0); break; }
        if (peer_bye || peer_restart) { net_message("THE RIVAL LEFT", 0); break; }
        if (quiet > 600) { net_message("CONNECTION LOST", "NO DATA FOR 10 SECONDS"); send_ctl(T_BYE, 0, 0); break; }
    }
}

/* ------------------------------------------------------------------ title */
static int title(void)
{
    static int sel = 0;
    static const char *const items[3] = {"VS CABLE (RS-232C)", "VS CPU", "2 PLAYERS (JOY 1+2)"};
    u8 prev = 0xff;
    int i, t = 0, demo_x = 0;
    spr_clear();
    fill_rows(0, 31, T_PANEL, PB_BG);
    put_big(7, 4, "TANK", PB_YELLOW);
    put_big(17, 4, "DUEL", PB_YELLOW);
    put_center(9, "A TWO PLAYER BATTLE", PB_GREY);
    put_center(26, "STICK: MOVE   A: FIRE", PB_GREY);
    put_center(28, "BULLETS BOUNCE ONCE", PB_GREY);
    put_center(30, "MPX68K SAMPLE GAME", PB_GREY);
    for (;;) {
        u8 j, e;
        wait_vblank();
        spr_flush();
        sound_tick();
        while (rx_get() >= 0) { }        /* nothing is listened to here */
        for (i = 0; i < 3; i++) {
            put_text(6, 15 + i * 3, i == sel ? ">" : " ", PB_YELLOW);
            put_text(8, 15 + i * 3, items[i], i == sel ? PB_BG : PB_GREY);
        }
        /* two tanks crossing the title */
        demo_x = (t >> 1) % 300;
        spr_clear();
        spr_set(0, demo_x - 20, 13 * 8 - 2, SP_TANK_RIGHT0 + ((t >> 2) & 1) * 3, PB_P1, 0);
        spr_set(1, 276 - demo_x, 13 * 8 - 2, SP_TANK_RIGHT0 + ((t >> 2) & 1) * 3, PB_P2, SPR_HR);
        j = read_joy(0);
        e = (u8)(j & ~prev);
        prev = j;
        if (e & IN_UP) { sel = (sel + 2) % 3; sound(SND_SELECT); }
        if (e & IN_DOWN) { sel = (sel + 1) % 3; sound(SND_SELECT); }
        if (e & IN_A) { sound(SND_GO); return sel; }
        t++;
        dbg.phase = 100;
    }
}

int main(void)
{
    irq_off();
    video_init();
    palette_init();
    load_patterns();
    fill_rows(0, 63, T_PANEL, PB_BG);
    spr_clear();
    spr_flush();
    sound_init();
    scc_init();
    video_on();
    for (;;) {
        int m = title();
        if (m == MODE_CABLE) play_cable();
        else play_local(m);
    }
    return 0;
}
