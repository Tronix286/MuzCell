/*
 * MCTEST.C - MuzCell hardware characterisation test
 *
 * Build (MS C 6.0, small model):   cl /AS /Ox mctest.c
 * Run:   mctest <base_port_hex> [sections]
 *        mctest 330            -> all sections, base port 330h
 *        mctest 330 FG         -> only sections F and G
 *
 * Sections:
 *   F  filter response: single bands HF/MF/LF/all, note sweep (D3=0)
 *   G  D3 (low-pass accent) and band combinations
 *   E  envelope bits D4/D5: attack, release, accent, retrigger
 *   P  per-voice level and polyphonic summing
 *   D  drum generators: all D0-D2 values, D3 off/on
 *   R  drum retrigger: how long must D4 stay low (gap sweep)
 *   T  tonal D4 retrigger gap sweep
 *
 * Start the WAV recording FIRST, then start the program, press any key to
 * abort.  The program writes MCTEST.LOG (copy it together with the WAV).
 * Do not run it around midnight (BIOS tick counter wraps).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef SIM
#include <conio.h>
#include <dos.h>
#endif
#include "mcell.h"

#define CLK_HZ 1021429L

static unsigned base = 0x330;
static FILE *lg;
/* v2: all log text is kept in RAM and written to disk only at the very end,
   so that no DOS disk/console I/O can delay the hardware writes. */
#define LOGBUF_SZ 40000
static char logbuf[LOGBUF_SZ];
static unsigned logn;
static unsigned long twt[512];   /* actual rel. BIOS tick of the key hardware write */
static int twn;
static unsigned long t0abs;
static unsigned long cur_start;
static unsigned long next_start;
static int slot_idx;

/* ---------------- hardware / time abstraction ---------------- */
#ifdef SIM
extern void hw_out(unsigned port, unsigned val);
extern unsigned long sim_now(void);
extern void sim_wait_us(unsigned long us);
extern int sim_kbhit(void);
#define OUTP(p,v)   hw_out((p),(v))
#define NOW_ABS()   sim_now()
#define KBHIT()     sim_kbhit()
#define WAIT_US(u)  sim_wait_us(u)
#else
#define OUTP(p,v)   outp((p),(v))
static volatile unsigned long far *bios_ticks =
    (volatile unsigned long far *)0x0040006CL;
#define NOW_ABS()   (*bios_ticks)
#define KBHIT()     kbhit()

static unsigned pit_read(void)
{
    unsigned lo, hi;
    _disable();
    outp(0x43, 0);
    lo = inp(0x40);
    hi = inp(0x40);
    _enable();
    return (hi << 8) | lo;
}

/* busy wait, resolution ~0.84 us (PIT ch.0), max a few seconds */
static void WAIT_US(unsigned long us)
{
    unsigned long target = (us * 1193UL) / 1000UL;
    unsigned long acc = 0;
    unsigned prev, cur;

    if (target == 0UL)
        return;
    prev = pit_read();
    while (acc < target)
    {
        cur = pit_read();
        acc += (unsigned)(prev - cur);
        prev = cur;
    }
}
#endif

static unsigned long rel_now(void)
{
    unsigned long n = NOW_ABS();
    if (n < t0abs)
        n += 1573040UL;
    return n - t0abs;
}

static void silence_all(void)
{
    int v;
    for (v = 0; v < 6; v++)
        OUTP(base + 8 + v, 0);
    OUTP(base + 0x0E, 0);
    OUTP(base + 0x0F, 0);
}

static void addlog(const char *s)
{
    unsigned n = (unsigned)strlen(s);
    if (logn + n < LOGBUF_SZ - 1)
    {
        memcpy(logbuf + logn, s, n);
        logn += n;
        logbuf[logn] = 0;
    }
}

static void flush_log(void)
{
    int i;
    char t[48];
    for (i = 0; i < twn; i++)
    {
        sprintf(t, "#TW %d %lu\n", i, twt[i]);
        addlog(t);
    }
    if (lg)
    {
        fwrite(logbuf, 1, logn, lg);
        fclose(lg);
        lg = 0;
    }
}

static void quit_now(void)
{
    silence_all();
    flush_log();
    exit(1);
}

static void wait_at(unsigned long rel)
{
    while (rel_now() < rel)
    {
        if (KBHIT())
        {
#ifndef SIM
            getch();
#endif
            quit_now();
        }
    }
}

static void hw_init(void)
{
    int r;
    OUTP(base + 0x0F, 0x80);
    for (r = 0x0E; r >= 0x08; r--)
        OUTP(base + r, 0);
    OUTP(base + 3, 0x3E);
    OUTP(base + 3, 0x7E);
    OUTP(base + 3, 0xBE);
    OUTP(base + 7, 0x3E);
    OUTP(base + 7, 0x7E);
    OUTP(base + 7, 0xBE);
    OUTP(base + 0x0F, 0);
}

static void set_period(int v, unsigned p)
{
    unsigned port = base + ((v < 3) ? v : (4 + v - 3));
    OUTP(port, p & 0xFF);
    OUTP(port, p >> 8);
}

static void tone_on(int v, int note, unsigned mix)
{
    set_period(v, period_table[note]);
    OUTP(base + 8 + v, mix);
}

static void mixer(int v, unsigned mix)
{
    OUTP(base + 8 + v, mix);
}

static void drum(int d, unsigned val)
{
    OUTP(base + 0x0E + d, val);
}

/* slot length in BIOS ticks (1 tick = 54.925 ms) */
static void begin(char sec, const char *desc, unsigned len,
                  unsigned period, const char *aux)
{
    silence_all();
    cur_start = next_start;
    next_start += len;
    wait_at(cur_start);
    {
        char line[200];
        sprintf(line, "%d,%lu,%u,%c,%s,%u,%s\n",
                slot_idx, cur_start, len, sec, desc, period, aux);
        addlog(line);
    }
    slot_idx++;
}

/* remember the real time (BIOS ticks since sync) of the key hardware write */
static void mark(void)
{
    if (slot_idx > 0 && slot_idx <= 512)
    {
        twt[slot_idx - 1] = rel_now();
        if (slot_idx > twn)
            twn = slot_idx;
    }
}

static void beep_group(void)
{
    int i;
    for (i = 0; i < 3; i++)
    {
        wait_at(next_start + (unsigned long)i * 8UL);
        tone_on(0, 81, 0x27);
        wait_at(next_start + (unsigned long)i * 8UL + 4UL);
        silence_all();
    }
}

/* ---------------- sections ---------------- */

static void sec_filter(void)
{
    static const unsigned char bands[4] = { 1, 2, 4, 7 };
    int b, n;
    char d[48], a[48];

    for (b = 0; b < 4; b++)
        for (n = 24; n <= 108; n += 3)
        {
            sprintf(d, "band%d D3=0 note%d", bands[b], n);
            sprintf(a, "mix=%d note=%d win=6-11", bands[b] | 0x20, n);
            begin('F', d, 14, period_table[n], a);
            wait_at(cur_start + 3);
            tone_on(0, n, bands[b] | 0x20);
            mark();
            wait_at(cur_start + 11);
        }
}

static void sec_d3(void)
{
    static const unsigned char bands[7] = { 1, 2, 4, 7, 3, 5, 6 };
    int b, n, d3;
    char d[48], a[48];

    for (b = 0; b < 7; b++)
        for (d3 = 0; d3 < 2; d3++)
        {
            if (d3 == 0 && b < 4)
                continue;           /* already covered by section F */
            for (n = 24; n <= 96; n += 6)
            {
                unsigned mix = bands[b] | 0x20 | (d3 ? 0x08 : 0);
                sprintf(d, "band%d D3=%d note%d", bands[b], d3, n);
                sprintf(a, "mix=%u note=%d win=6-11", mix, n);
                begin('G', d, 14, period_table[n], a);
                wait_at(cur_start + 3);
                tone_on(0, n, mix);
                mark();
                wait_at(cur_start + 11);
            }
        }
}

typedef struct {
    const char *name;
    int n;
    unsigned t[6];
    unsigned char m[6];     /* mixer value (all bands = 07h) | D4/D5 bits */
    unsigned long us[6];    /* busy wait after event */
} EnvMode;

static const EnvMode env_modes[11] = {
 {"D5 only; release D5",             2, {4,28},          {0x27,0x07},                 {0,0}},
 {"D4 only; release D4",             2, {4,28},          {0x17,0x07},                 {0,0}},
 {"D4+D5; release both",             2, {4,28},          {0x37,0x07},                 {0,0}},
 {"D4+D5; release D5 only",          2, {4,28},          {0x37,0x17},                 {0,0}},
 {"D5 then add D4 at 16",            3, {4,16,36},       {0x27,0x37,0x07},            {0,0,0}},
 {"D5 with D4 pulse set 12 reset 24",    4, {4,12,24,40},    {0x27,0x37,0x27,0x07},       {0,0,0,0}},
 {"D4 only retrig via reset 100ms",  4, {4,18,20,40},    {0x17,0x07,0x17,0x07},       {0,0,0,0}},
 {"D4 only rewrite without edge",    3, {4,18,40},       {0x17,0x17,0x07},            {0,0,0}},
 {"D4+D5 retrig D4 low 20ms",        4, {4,18,18,40},    {0x37,0x27,0x37,0x07},       {0,20000UL,0,0}},
 {"no bands D4+D5 (silence?)",       2, {4,28},          {0x30,0x00},                 {0,0}},
 {"D5 re-attack after 1 tick off",   4, {4,18,19,40},    {0x27,0x07,0x27,0x07},       {0,0,0,0}}
};

static void sec_env(void)
{
    static const int notes[2] = { 48, 72 };
    int m, k, e;
    char d[64], a[96], tmp[16];

    for (k = 0; k < 2; k++)
        for (m = 0; m < 11; m++)
        {
            const EnvMode *em = &env_modes[m];
            sprintf(d, "%s note%d", em->name, notes[k]);
            sprintf(a, "note=%d mode=%d ev=", notes[k], m + 1);
            for (e = 0; e < em->n; e++)
            {
                sprintf(tmp, "%s%u", e ? ";" : "", em->t[e]);
                strcat(a, tmp);
            }
            begin('E', d, 60, period_table[notes[k]], a);
            set_period(0, period_table[notes[k]]);
            for (e = 0; e < em->n; e++)
            {
                wait_at(cur_start + em->t[e]);
                mixer(0, em->m[e]);
                if (e == 0)
                    mark();
                if (em->us[e])
                    WAIT_US(em->us[e]);
            }
        }
}

static void sec_poly(void)
{
    static const int chord[6] = { 60, 64, 67, 72, 76, 79 };
    int v, n;
    char d[64], a[64];

    for (v = 0; v < 6; v++)
    {
        sprintf(d, "voice %d alone note60", v);
        sprintf(a, "mix=39 note=60 voice=%d win=6-11", v);
        begin('P', d, 14, period_table[60], a);
        wait_at(cur_start + 3);
        tone_on(v, 60, 0x27);
        mark();
        wait_at(cur_start + 11);
    }
    for (n = 1; n <= 6; n++)
    {
        sprintf(d, "%d voices chord", n);
        sprintf(a, "mix=39 note=60 nvoices=%d kind=chord win=6-11", n);
        begin('P', d, 14, period_table[60], a);
        wait_at(cur_start + 3);
        for (v = 0; v < n; v++)
            tone_on(v, chord[v], 0x27);
        wait_at(cur_start + 11);
    }
    for (n = 1; n <= 6; n++)
    {
        sprintf(d, "%d voices unison", n);
        sprintf(a, "mix=39 note=60 nvoices=%d kind=unison win=6-11", n);
        begin('P', d, 14, period_table[60], a);
        wait_at(cur_start + 3);
        for (v = 0; v < n; v++)
            tone_on(v, 60, 0x27);
        wait_at(cur_start + 11);
    }
}

static void sec_drum(void)
{
    int dn, val, d3;
    char d[48], a[64];

    for (dn = 0; dn < 2; dn++)
        for (val = 0; val < 8; val++)
            for (d3 = 0; d3 < 2; d3++)
            {
                unsigned reg = val | (d3 ? 0x08 : 0);
                sprintf(d, "drum%d D0-2=%d D3=%d", dn, val, d3);
                sprintf(a, "drum=%d val=%d d3=%d ev=4", dn, val, d3);
                begin('D', d, 36, 0, a);
                wait_at(cur_start + 4);
                drum(dn, reg | 0x10);
                mark();
                wait_at(cur_start + 30);
            }
}

static const unsigned long gaps[11] =
    { 0UL, 20UL, 100UL, 250UL, 500UL, 1000UL, 2000UL, 5000UL,
      10000UL, 20000UL, 50000UL };

static void sec_drum_retrig(void)
{
    int dn, g;
    char d[48], a[80];
    unsigned reg = 0x01;            /* D0-2 = 1, D3 = 0 */

    for (dn = 0; dn < 2; dn++)
        for (g = 0; g < 11; g++)
        {
            sprintf(d, "drum%d retrigger gap %lu us", dn, gaps[g]);
            sprintf(a, "drum=%d val=1 gap_us=%lu ev=3;10", dn, gaps[g]);
            begin('R', d, 24, 0, a);
            wait_at(cur_start + 3);
            drum(dn, reg | 0x10);
            mark();
            wait_at(cur_start + 10);
            drum(dn, reg);
            WAIT_US(gaps[g]);
            drum(dn, reg | 0x10);
            wait_at(cur_start + 22);
        }
}

static void sec_tone_retrig(void)
{
    int g;
    char d[48], a[80];

    for (g = 0; g < 11; g++)
    {
        sprintf(d, "tone D4 retrigger gap %lu us", gaps[g]);
        sprintf(a, "note=60 mix=23 gap_us=%lu ev=3;10", gaps[g]);
        begin('T', d, 24, period_table[60], a);
        set_period(0, period_table[60]);
        wait_at(cur_start + 3);
        mixer(0, 0x17);
        mark();
        wait_at(cur_start + 10);
        mixer(0, 0x07);
        WAIT_US(gaps[g]);
        mixer(0, 0x17);
        wait_at(cur_start + 22);
    }
}

int main(int argc, char **argv)
{
    const char *sec = "FGEPDRT";
    unsigned tmp;

    if (argc > 1)
    {
        if (sscanf(argv[1], "%x", &tmp) == 1)
            base = tmp;
    }
    if (argc > 2)
        sec = argv[2];

    lg = fopen("MCTEST.LOG", "w");
    if (!lg)
    {
        printf("cannot open MCTEST.LOG\n");
        return 1;
    }
    {
        char h[100];
        sprintf(h, "#MCTEST v2 base=%x clk=%ld tick_hz=18.2065\n", base, CLK_HZ);
        addlog(h);
    }
    printf("MuzCell test, base %Xh, sections %s\n", base, sec);
    printf("Start WAV recording now, then press ENTER...\n");
#ifndef SIM
    getchar();
#endif
    hw_init();
    silence_all();

    /* 2 s of silence (noise floor), then sync beeps */
    {
        unsigned long s = NOW_ABS();
        while ((NOW_ABS() - s) < 36UL)
            ;
    }
    t0abs = NOW_ABS();
    next_start = 0;
    beep_group();
    addlog("#SYNC 0\n");
    next_start = 30;

    if (strchr(sec, 'F')) sec_filter();
    if (strchr(sec, 'G')) sec_d3();
    if (strchr(sec, 'E')) sec_env();
    if (strchr(sec, 'P')) sec_poly();
    if (strchr(sec, 'D')) sec_drum();
    if (strchr(sec, 'R')) sec_drum_retrig();
    if (strchr(sec, 'T')) sec_tone_retrig();

    silence_all();
    next_start += 20;
    {
        char h[40];
        sprintf(h, "#END %lu\n", next_start);
        addlog(h);
    }
    beep_group();
    silence_all();
    flush_log();
    printf("\nDone. Stop the recording; keep MCTEST.LOG.\n");
    return 0;
}
