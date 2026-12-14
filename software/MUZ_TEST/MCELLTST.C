
#include <stdio.h>
#include <stdlib.h>
#include <dos.h>
#include <conio.h>

#define MCELL_BASE     0x300

#define VOICES         6
#define DRUMS          2

#define TEST_DELAY     300
#define DRUM_DELAY     250
#define GAP_DELAY      100

static unsigned char ChanReg[VOICES] =
    { 0, 1, 2, 4, 5, 6 };

/*
 * Test divisors.
 * These are raw values written to the VI53,
 * not assumed frequencies in Hz.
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

static unsigned long TestNumber = 0;

/* -------------------------------------------------- */
/* BIOS wait: INT 15h, AH=86h, CX:DX = microseconds   */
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
    int j;

    /* Disable GATE */
    outp(MCELL_BASE + 0x0F, 0x80);

    /* Clear mixer registers and drum register */
    for (i = 0x0E; i >= 0x08; i--)
        outp(MCELL_BASE + i, 0);

    /* First VI53 */
    outp(MCELL_BASE + 3, 0x3E);
    outp(MCELL_BASE + 3, 0x7E);
    outp(MCELL_BASE + 3, 0xBE);

    /* Second VI53 */
    outp(MCELL_BASE + 7, 0x3E);
    outp(MCELL_BASE + 7, 0x7E);
    outp(MCELL_BASE + 7, 0xBE);

    /* Enable GATE */
    outp(MCELL_BASE + 0x0F, 0);

    for (j = 0; j < VOICES; j++)
        outp(MCELL_BASE + 8 + j, 0);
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
    unsigned char voice,
    unsigned int divisor,
    unsigned char mixer,
    unsigned int duration)
{
    stop_all();

    set_frequency(voice, divisor);

    outp(MCELL_BASE + 8 + voice, mixer);

    wait_ms(duration);

    outp(MCELL_BASE + 8 + voice, 0);

    wait_ms(GAP_DELAY);
}

/* -------------------------------------------------- */
/* Print test information                              */
/* -------------------------------------------------- */

static void log_tone(
    unsigned char voice,
    unsigned int divisor,
    unsigned char mixer)
{
    printf(
        "%lu TONE voice=%u divisor=%u mixer=%02X\n",
        ++TestNumber,
        voice,
        divisor,
        mixer
    );
}

/* -------------------------------------------------- */
/* Test all 64 mixer combinations                      */
/* -------------------------------------------------- */

static void test_mixers(void)
{
    unsigned char filters;
    unsigned char d3;
    unsigned char env;
    unsigned char mixer;

    printf("\n=== MIXER TEST ===\n");

    for (filters = 0; filters < 8; filters++)
    {
        for (d3 = 0; d3 < 2; d3++)
        {
            for (env = 0; env < 4; env++)
            {
                mixer = filters;

                if (d3)
                    mixer |= 0x08;

                if (env == 1)
                    mixer |= 0x10;
                else if (env == 2)
                    mixer |= 0x20;
                else if (env == 3)
                    mixer |= 0x30;

                log_tone(0, 2712, mixer);

                play_tone(0, 2712, mixer, TEST_DELAY);
            }
        }
    }
}


/* -------------------------------------------------- */
/* Test frequency divisors                             */
/* Mixer is fixed at 0x37                              */
/* -------------------------------------------------- */

static void test_divisors(void)
{
    unsigned int i;
    unsigned int divisor;

    printf("\n=== DIVISOR TEST ===\n");

    for (i = 0; i < DIV_COUNT; i++)
    {
        divisor = TestDivisors[i];

        printf(
            "%lu FREQ divisor=%u mixer=37\n",
            ++TestNumber,
            divisor
        );

        play_tone(0, divisor, 0x37, TEST_DELAY);
    }
}


/* -------------------------------------------------- */
/* Test drum generators                                */
/* -------------------------------------------------- */

static void test_drums(void)
{
    unsigned char drum;
    unsigned char control;
    unsigned char trigger;
    unsigned char value;
    unsigned int port;

    printf("\n=== DRUM TEST ===\n");

    for (drum = 0; drum < DRUMS; drum++)
    {
        port = MCELL_BASE + 0x0E + drum;

        printf("\nDRUM %u PORT=%03X\n", drum, port);

        for (control = 0; control < 16; control++)
        {
            for (trigger = 0; trigger < 2; trigger++)
            {
                value = control;

                if (trigger)
                    value |= 0x10;

                printf(
                    "%lu DRUM channel=%u value=%02X\n",
                    ++TestNumber,
                    drum,
                    value
                );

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
    printf("MuzCell hardware test\n");
    printf("Base port: %03X\n", MCELL_BASE);

    printf("\nIMPORTANT:\n");
    printf("Connect audio recording before starting.\n");
    printf("The test will run automatically.\n");
    printf("\nPress any key to begin...\n");

    getch();

    mcell_reset();

    printf("\nRecording sequence started.\n");

    wait_ms(1000);

    test_mixers();

    test_divisors();

    test_drums();

    stop_all();

    wait_ms(1000);

    mcell_reset();

    printf("\nTest completed.\n");
    printf("Total test steps: %lu\n", TestNumber);

    return 0;
}
