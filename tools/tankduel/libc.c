/* libc.c -- the few runtime helpers GCC expects, written for a plain 68000
 * (the cross toolchain's libgcc is built for 68020+). */
typedef unsigned long u32;

void *memset(void *d, int c, unsigned long n)
{
    unsigned char *p = d;
    while (n--) *p++ = (unsigned char)c;
    return d;
}

void *memcpy(void *d, const void *s, unsigned long n)
{
    unsigned char *p = d;
    const unsigned char *q = s;
    while (n--) *p++ = *q++;
    return d;
}

/* __mulsi3 is in crt0.s: GCC turns any C version back into a call to itself. */

static u32 udivmod(u32 n, u32 d, u32 *rem)
{
    u32 q = 0, r = 0;
    int i;
    if (d == 0) { *rem = n; return 0xffffffffUL; }
    for (i = 31; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1);
        if (r >= d) { r -= d; q |= 1UL << i; }
    }
    *rem = r;
    return q;
}

u32 __udivsi3(u32 n, u32 d) { u32 r; return udivmod(n, d, &r); }
u32 __umodsi3(u32 n, u32 d) { u32 r; udivmod(n, d, &r); return r; }

long __divsi3(long n, long d)
{
    int neg = 0;
    u32 r, q;
    if (n < 0) { n = -n; neg ^= 1; }
    if (d < 0) { d = -d; neg ^= 1; }
    q = udivmod((u32)n, (u32)d, &r);
    return neg ? -(long)q : (long)q;
}

long __modsi3(long n, long d)
{
    int neg = n < 0;
    u32 r;
    if (n < 0) n = -n;
    if (d < 0) d = -d;
    udivmod((u32)n, (u32)d, &r);
    return neg ? -(long)r : (long)r;
}
