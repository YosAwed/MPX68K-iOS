/* harness.c -- runs the MPX68K emulation core without a screen, for testing
 * TANK DUEL (or any self-booting XDF) on Linux or macOS.
 *
 *   -rom IPLROM.DAT -xdf disk.xdf -frames N   boot the disk from FDD0
 *   -joy file        "frame hexbits" lines: joystick 1 from that frame on
 *                    (bits as X68000_Joystick_Set: 1 up 2 down 4 left 8 right
 *                    20 trigger A, 40 trigger B)
 *   -random F        random stick and trigger A from frame F (-seed S)
 *   -shot F out.ppm  screenshot at frame F (repeatable)
 *   -watch HEXADDR -log file   log the 8 longwords there whenever they change
 *   -linkfd FD       RS-232C cable over an already connected socket
 *   -fps R           pace frames in real time (default: as fast as possible)
 *   -mhz N           CPU clock passed to X68000_Update (default 10; the app uses 24)
 *   -delay MS -jitter MS   hold outgoing cable bytes (order kept)
 *   -cut F N         pull the cable at frame F for N frames
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <errno.h>
#include <poll.h>

void X68000_Init(const long samplingrate);
void X68000_Update(const long clockMHz, const int vsync);
unsigned char *X68000_GetIPLROMPointer(void);
unsigned char *X68000_GetCGROMPointer(void);
void X68000_GetImage(unsigned char *data);
int X68000_GetScreenWidth(void);
int X68000_GetScreenHeight(void);
void X68000_Monitor_WriteB(unsigned int addr, unsigned char val);
unsigned char X68000_Monitor_ReadB(unsigned int addr);
unsigned int X68000_Monitor_ReadD(unsigned int addr);
unsigned short X68000_Monitor_ReadW(unsigned int addr);
void X68000_Reset(void);
unsigned char *X68000_GetSRAMPointer(void);
unsigned char *X68000_GetDiskImageBufferPointer(const long, const long);
void X68000_LoadFDD(const long, const char*);
unsigned m68000_get_reg(int);
void X68000_Joystick_Set(unsigned char num, unsigned char data);
void SCC_LinkSetConnected(int connected);
void SCC_LinkFeed(const unsigned char *data, int len);
int SCC_LinkDrain(unsigned char *buf, int max);
extern unsigned char Draw_DrawFlag;

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

#define MAXQ 4096
static struct { double at; int n; unsigned char b[512]; } q[MAXQ];
static int qh, qt;

int main(int argc, char **argv)
{
    const char *rom = NULL, *xdf = NULL, *joyfile = NULL, *tag = "A", *logpath = NULL;
    int frames = 600, linkfd = -1, cutat = -1, cutlen = 0;
    double fps = 0, delay = 0, jitter = 0;
    long mhz = 10;
    unsigned seed = 1; int randfrom = -1;
    char *shots[64]; int shotf[64], nshots = 0;
    unsigned watch = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-rom")) rom = argv[++i];
        else if (!strcmp(argv[i], "-xdf")) xdf = argv[++i];
        else if (!strcmp(argv[i], "-frames")) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-joy")) joyfile = argv[++i];
        else if (!strcmp(argv[i], "-linkfd")) linkfd = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-fps")) fps = atof(argv[++i]);
        else if (!strcmp(argv[i], "-mhz")) mhz = atol(argv[++i]);
        else if (!strcmp(argv[i], "-delay")) delay = atof(argv[++i]);
        else if (!strcmp(argv[i], "-jitter")) jitter = atof(argv[++i]);
        else if (!strcmp(argv[i], "-seed")) seed = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-random")) randfrom = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-tag")) tag = argv[++i];
        else if (!strcmp(argv[i], "-watch")) watch = strtoul(argv[++i], NULL, 16);
        else if (!strcmp(argv[i], "-log")) logpath = argv[++i];
        else if (!strcmp(argv[i], "-cut")) { cutat = atoi(argv[++i]); cutlen = atoi(argv[++i]); }
        else if (!strcmp(argv[i], "-shot")) { shotf[nshots] = atoi(argv[++i]); shots[nshots++] = argv[++i]; }
    }
    srand(seed);
    FILE *f = fopen(rom, "rb"); fread(X68000_GetIPLROMPointer(), 1, 0x20000, f); fclose(f);
    memset(X68000_GetCGROMPointer(), 0xff, 0xc0000);
    X68000_Init(44100);
    X68000_GetSRAMPointer()[0x28 ^ 1] = 14;   /* contrast, as a used machine has it */
    X68000_Reset();
    {
        f = fopen(xdf, "rb"); fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        unsigned char *b = X68000_GetDiskImageBufferPointer(0, sz);
        if (fread(b, 1, sz, f) != (size_t)sz) return 1;
        fclose(f);
        X68000_LoadFDD(0, xdf);
        X68000_Reset();
    }

    int joyf[1024], joyv[1024], nj = 0;
    if (joyfile) { f = fopen(joyfile, "r"); while (nj < 1024 && fscanf(f, "%d %x", &joyf[nj], &joyv[nj]) == 2) nj++; fclose(f); }
    if (linkfd >= 0) { fcntl(linkfd, F_SETFL, O_NONBLOCK); SCC_LinkSetConnected(1); }
    FILE *log = logpath ? fopen(logpath, "w") : NULL;
    static unsigned char img[1024 * 1024 * 4];
    double t0 = now_ms();
    int joy = 0, ji = 0, randhold = 0;
    unsigned lastgf = 0xffffffff;
    int cut = 0;
    for (int fr = 0; fr < frames; fr++) {
        while (ji < nj && joyf[ji] <= fr) joy = joyv[ji++];
        if (randfrom >= 0 && fr >= randfrom) {
            if (--randhold <= 0) { static const int dirs[9] = {0,1,2,4,8,5,9,6,10}; joy = dirs[rand() % 9] | ((rand() % 3 == 0) ? 0x20 : 0); randhold = 5 + rand() % 30; }
        }
        X68000_Joystick_Set(0, joy);
        if (linkfd >= 0) {
            if (cutat >= 0 && fr == cutat) { SCC_LinkSetConnected(0); cut = 1; }
            if (cut && fr == cutat + cutlen) { SCC_LinkSetConnected(1); cut = 0; }
            unsigned char buf[512]; int n;
            while ((n = SCC_LinkDrain(buf, sizeof buf)) > 0) {
                if (cut) continue;
                double at = now_ms() + delay + (jitter > 0 ? jitter * (rand() / (double)RAND_MAX) : 0);
                if (qt != qh && q[(qt + MAXQ - 1) % MAXQ].at > at) at = q[(qt + MAXQ - 1) % MAXQ].at;
                q[qt].at = at; q[qt].n = n; memcpy(q[qt].b, buf, n); qt = (qt + 1) % MAXQ;
            }
            double t = now_ms();
            while (qh != qt && q[qh].at <= t) {
                const unsigned char *p = q[qh].b; int left = q[qh].n;
                while (left > 0) { int w = write(linkfd, p, left); if (w < 0) { if (errno == EAGAIN) { struct pollfd pf = {linkfd, POLLOUT, 0}; poll(&pf, 1, 10); continue; } break; } p += w; left -= w; }
                qh = (qh + 1) % MAXQ;
            }
            while ((n = read(linkfd, buf, sizeof buf)) > 0) if (!cut) SCC_LinkFeed(buf, n);
        }
        X68000_Update(mhz, 0);
        Draw_DrawFlag = 1;
        if (watch && log) {
            static unsigned last[8]; unsigned cur[8]; int ch = 0;
            for (int k = 0; k < 8; k++) { cur[k] = X68000_Monitor_ReadD(watch + 4 * k); if (cur[k] != last[k]) ch = 1; }
            if (ch) {
                fprintf(log, "%d", fr);
                for (int k = 1; k < 8; k++) fprintf(log, " %08x", cur[k]);
                fprintf(log, "\n");
                memcpy(last, cur, sizeof last);
            }
        }
        for (int s = 0; s < nshots; s++) if (shotf[s] == fr) {
            int w = X68000_GetScreenWidth(), h = X68000_GetScreenHeight();
            X68000_GetImage(img);
            FILE *o = fopen(shots[s], "wb"); fprintf(o, "P6 %d %d 255\n", w, h);
            for (int k = 0; k < w * h; k++) fwrite(img + k * 4, 1, 3, o);
            fclose(o);
        }
        if (fps > 0) { double target = t0 + (fr + 1) * 1000.0 / fps; double d = target - now_ms(); if (d > 0) usleep((useconds_t)(d * 1000)); }
    }
    if (log) fclose(log);
    fprintf(stderr, "[%s] done %d frames pc=%06x\n", tag, frames, m68000_get_reg(1));
    return 0;
}
