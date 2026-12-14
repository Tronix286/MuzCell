
#include <stdio.h>
#include <stdlib.h>
#include <dos.h>
#include <conio.h>

#define MCELL_BASE       0x300

#define VOICES           6
#define DRUMS            2

#define TEST_DELAY       220
#define DRUM_DELAY       200
#define GAP_DELAY        80

#define MARKER_DIVISOR   768
#define MARKER_LONG      650
#define MARKER_SHORT     180
#define MARKER_GAP       180

static unsigned char ChanReg[VOICES] =
    { 0, 1, 2, 4, 5, 6 };

/*
 * Raw VI53 divisors.
 * Their actual frequency depends on the hardware clock.
 */
static unsigned int TestDivisors[] =
{
    4095,
    3072,
    2712,
    2048,
    1536,
    1024,
    768
};

#define DIV_COUNT \
    (sizeof(TestDivisors) / sizeof(TestDivisors[0]))

/*
 * Representative filter combinations for D4/D5 tests.
 */
static unsigned char EnvFilters[] =
{
    0x01,
    0x02,
    0x04,
    0x07
};

#define ENV_FILTER_COUNT \
    (sizeof(EnvFilters) / sizeof(EnvFilters[0]))

/* -------------------------------------------------- */
/* BIOS wait: INT 15h, AH=86h                          */
/* -------------------------------------------------- */

static void wait_ms(unsigned int ms)
{
    union REGS inregs;
    union REGS outregs;
    unsigned long us;

    us = (unsigned long)ms * 1000UL;

    inregs.x.ax = 0x8600;
    inregs.x.cx = (unsigned int)(us >> 16);
    inregs.x.dx = (unsigned int)(us & 0xFFFF);

    int86(0x15, &inregs, &outregs);
}

/* -------------------------------------------------- */
/* Hardware initialization                            */
/* -------------------------------------------------- */

static void mcell_reset(void)
{
    int i;

    outp(MCELL_BASE + 0x0F, 0x80);

    for (i = 0x0E; i >= 0x08; i--)
        outp(MCELL_BASE + i, 0);

    outp(MCELL_BASE + 3, 0x3E);
    outp(MCELL_BASE + 3, 0x7E);
    outp(MCELL_BASE + 3, 0xBE);

    outp(MCELL_BASE + 7, 0x3E);
    outp(MCELL_BASE + 7, 0x7E);
    outp(MCELL_BASE + 7, 0xBE);

    outp(MCELL_BASE + 0x0F, 0);

    for (i = 0; i < VOICES; i++)
        outp(MCELL_BASE + 8 + i, 0);
}

/* -------------------------------------------------- */
/* Stop all sound                                      */
/* -------------------------------------------------- */

static void stop_all(void)
{
    int i;

    for (i = 0; i < VOICES; i++)
        outp(MCELL_BASE + 8 + i, 0);

    outp(MCELL_BASE + 0x0E, 0);
    outp(MCELL_BASE + 0x0F, 0);
}

/* -------------------------------------------------- */
/* Set VI53 divisor                                    */
/* -------------------------------------------------- */

static void set_frequency(
    unsigned char voice,
    unsigned int divisor)
{
    unsigned int port;

    port = MCELL_BASE + ChanReg[voice];

    outp(port, divisor & 0xFF);
    outp(port, (divisor >> 8) & 0xFF);
}

/* -------------------------------------------------- */
/* Play one tone                                       */
/* -------------------------------------------------- */

static void play_tone(
    unsigned int divisor,
    unsigned char mixer,
    unsigned int duration)
{
    stop_all();

    set_frequency(0, divisor);

    outp(MCELL_BASE + 8, mixer);

    wait_ms(duration);

    outp(MCELL_BASE + 8, 0);

    wait_ms(GAP_DELAY);
}

/* -------------------------------------------------- */
/* Synchronization marker                              */
/* Pattern: LONG - SHORT - LONG                        */
/* -------------------------------------------------- */

static void marker_pulse(unsigned int duration)
{
    outp(MCELL_BASE + 8, 0x37);

    wait_ms(duration);

    outp(MCELL_BASE + 8, 0);

    wait_ms(MARKER_GAP);
}

static void play_marker(void)
{
    stop_all();

    set_frequency(0, MARKER_DIVISOR);

    marker_pulse(MARKER_LONG);
    marker_pulse(MARKER_SHORT);
    marker_pulse(MARKER_LONG);

    stop_all();

    wait_ms(500);
}

/* -------------------------------------------------- */
/* Test filter combinations at 7 frequencies          */
/* D4/D5 fixed to 0x20                                 */
/* 8 filters x 2 D3 states x 7 divisors = 112 tests   */
/* -------------------------------------------------- */

static void test_filter_sweep(void)
{
    unsigned int i;
    unsigned char filters;
    unsigned char d3;
    unsigned char mixer;

    printf("\nFILTER SWEEP\n");
    play_marker();

    for (i = 0; i < DIV_COUNT; i++)
    {
        for (filters = 0; filters < 8; filters++)
        {
            for (d3 = 0; d3 < 2; d3++)
            {
                mixer = filters | 0x20;

                if (d3)
                    mixer |= 0x08;

                play_tone(
                    TestDivisors[i],
                    mixer,
                    TEST_DELAY
                );
            }
        }
    }
}

/* -------------------------------------------------- */
/* Test D4/D5 combinations                             */
/* 4 filters x 2 D3 states x 4 env modes = 32 tests    */
/* Fixed divisor: 2712                                 */
/* -------------------------------------------------- */

static void test_envelope_bits(void)
{
    unsigned int i;
    unsigned char d3;
    unsigned char env;
    unsigned char mixer;

    static unsigned char EnvModes[] =
    {
        0x00,
        0x10,
        0x20,
        0x30
    };

    printf("\nD4/D5 TEST\n");
    play_marker();

    for (i = 0; i < ENV_FILTER_COUNT; i++)
    {
        for (d3 = 0; d3 < 2; d3++)
        {
            for (env = 0; env < 4; env++)
            {
                mixer = EnvFilters[i] | EnvModes[env];

                if (d3)
                    mixer |= 0x08;

                play_tone(2712, mixer, TEST_DELAY);
            }
        }
    }
}

/* -------------------------------------------------- */
/* Reference divisor test                              */
/* Fixed mixer: 0x37                                   */
/* -------------------------------------------------- */

static void test_divisors(void)
{
    unsigned int i;

    printf("\nDIVISOR TEST\n");
    play_marker();

    for (i = 0; i < DIV_COUNT; i++)
    {
        play_tone(
            TestDivisors[i],
            0x37,
            TEST_DELAY
        );
    }
}

/* -------------------------------------------------- */
/* Test both drum generators                           */
/* 2 channels x 16 control values x 2 trigger states   */
/* = 64 tests                                          */
/* -------------------------------------------------- */

static void test_drums(void)
{
    unsigned char drum;
    unsigned char control;
    unsigned char trigger;
    unsigned char value;
    unsigned int port;

    printf("\nDRUM TEST\n");
    play_marker();

    for (drum = 0; drum < DRUMS; drum++)
    {
        port = MCELL_BASE + 0x0E + drum;

        for (control = 0; control < 16; control++)
        {
            for (trigger = 0; trigger < 2; trigger++)
            {
                value = control;

                if (trigger)
                    value |= 0x10;

                stop_all();

                outp(port, value);

                wait_ms(DRUM_DELAY);

                outp(port, 0);

                wait_ms(GAP_DELAY);
            }
        }
    }
}

/* -------------------------------------------------- */
/* Main                                                */
/* -------------------------------------------------- */

int main(void)
{
    printf("MuzCell hardware characterization\n");
    printf("Base port: %03X\n", MCELL_BASE);

    printf("\nRecording sequence:\n");
    printf("1. Filter sweep\n");
    printf("2. D4/D5 combinations\n");
    printf("3. Frequency divisors\n");
    printf("4. Drum generators\n");

    printf("\nConnect audio recording.\n");
    printf("Press any key to begin...\n");

    getch();

    mcell_reset();

    wait_ms(1000);

    /*
     * Initial synchronization marker.
     */
    play_marker();

    test_filter_sweep();
    test_envelope_bits();
    test_divisors();
    test_drums();

    stop_all();

    wait_ms(1000);

    mcell_reset();

    printf("\nTest completed.\n");

    return 0;
}
