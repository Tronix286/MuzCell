/*
 * MuzCell (ISA "Muzykalnaya yacheika") output for SoftMPU - MIDI.C
 * MCELL patch rev 1.5 (2026-12-15)
 * Build: Microsoft C 6.0, small model.  Header: mcell.h
 * rev 1.4 verified on hardware: 80386DX-40, EMM386, SoftMPU "output mcell"
 * (PX player, Monkey Island).  Settings: MCELL_DRUM_GAP_LOOPS 400,
 * MCELL_DRUM_HOLD 10, MCELL_TIMED_DECAY 1 (PIANO 150, PLUCK 40).
 * rev 1.5 (not yet tried on hardware): decay times as in CMS rev 1.9:
 * piano 190, chromatic percussion 190, pizzicato strings 65 ticks.
 */
/*
 *  Copyright (C) 2002-2013  The DOSBox Team
 *  Copyright (C) 2013-2014  bjt, elianda
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

/*
 * ------------------------------------------
 * SoftMPU by bjt - Software MPU-401 Emulator
 * ------------------------------------------
 *
 * Based on original midi.c from DOSBox
 *
 */

/* SOFTMPU: Moved exported functions & types to header */
#include "export.h"
#include "mcell.h" /* PATCH: period_table[], ratio_hi[], ratio_lo[] */
//#include <math.h>

/* SOFTMPU: Don't need these includes */
/*#include <assert.h>
#include <assert.h>
#include <string.h>
#include <stdlib.h>
#include <string>
#include <algorithm>

#include "SDL.h"

#include "dosbox.h"
#include "cross.h"
#include "support.h"
#include "setup.h"
#include "mapper.h"
#include "pic.h"
#include "hardware.h"
#include "timer.h"*/

/* SOFTMPU: Additional defines, typedefs etc. for C */
typedef unsigned long Bit32u;
typedef int Bits;

#define SYSEX_SIZE 1024
#define RAWBUF  1024

/* SOFTMPU: Note tracking for RA-50 */
#define MAX_TRACKED_CHANNELS 16
#define MAX_TRACKED_NOTES 8

#define MAX_MCELL_CHANNELS 6

#define DEFAULT_VOLUME 127

/* PATCH: tunables */
#define MCELL_CLEAN_RELEASE  1   /* release writes D4=D5=0 so next note gets a D4 0->1 edge */
#define MCELL_VEL_BRIGHTNESS 1   /* soft notes drop the HF band */
#define VIB_DELAY_TICKS      20  /* 100 Hz ticks before vibrato starts (0.2 s) */
#define VIB_RAMP_TICKS       30  /* ticks to reach full depth */

/* Drums.  After a hit the start bit D4 is cleared (drum register written 0)
   once MCELL_DRUM_HOLD updates of the RTC handler have passed (one update =
   40 RTC ticks, about 10 ms at 4 kHz).  A hit while D4 is still high writes
   D4 low, spins for MCELL_DRUM_GAP_LOOPS reads of port 61h (400 = ~0.4 ms on
   an AT bus; never set 0) and writes D4 high again. */
#define MCELL_DRUM_GAP_LOOPS 400
#define MCELL_DRUM_HOLD      10

/* PATCH: PLAYERR-style timed attack -> decay.  The hardware envelope has no
   usable "fast, no hold" mode here (D4 alone loses notes), so every voice is
   written with hold and would sound until note-off.  For plucked / struck
   timbres (envelope 2) and for the piano the RTC handler writes the release
   mixer after N ticks (one tick = 40 RTC counts, about 9.8 ms), while the key
   is still down.  0 = sustain until note-off.  MCELL_TIMED_DECAY 0 restores
   the old behaviour. */
#define MCELL_TIMED_DECAY    1
#define MCELL_PIANO_DECAY    190   /* 1.9 s (was 150) */
#define MCELL_PLUCK_DECAY    40    /* 0.4 s fallback */
#define MCELL_PIZZ_DECAY     65    /* 0.65 s, pizzicato strings only (was 40) */

static char* MIDI_welcome_msg = "\xf0\x41\x10\x16\x12\x20\x00\x00    SoftMPU v1.9    \x24\xf7"; /* SOFTMPU */

static Bit8u MIDI_note_off[3] = { 0x80,0x00,0x00 }; /* SOFTMPU */

static Bit8u MIDI_evt_len[256] = {
  0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,  // 0x00
  0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,  // 0x10
  0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,  // 0x20
  0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,  // 0x30
  0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,  // 0x40
  0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,  // 0x50
  0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,  // 0x60
  0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,  // 0x70

  3,3,3,3, 3,3,3,3, 3,3,3,3, 3,3,3,3,  // 0x80
  3,3,3,3, 3,3,3,3, 3,3,3,3, 3,3,3,3,  // 0x90
  3,3,3,3, 3,3,3,3, 3,3,3,3, 3,3,3,3,  // 0xa0
  3,3,3,3, 3,3,3,3, 3,3,3,3, 3,3,3,3,  // 0xb0

  2,2,2,2, 2,2,2,2, 2,2,2,2, 2,2,2,2,  // 0xc0
  2,2,2,2, 2,2,2,2, 2,2,2,2, 2,2,2,2,  // 0xd0

  3,3,3,3, 3,3,3,3, 3,3,3,3, 3,3,3,3,  // 0xe0

  0,2,3,2, 0,0,1,0, 1,0,1,1, 1,0,1,0   // 0xf0
};



//static unsigned char octavetable[128] = {                         /* note # */
//        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,                          /*  0 */
//        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,                          /* 12 */
//        0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1,                          /* 24 */
//        1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2,                          /* 36 */
//        2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3,                          /* 48 */
//        3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4,                          /* 60 */
//        4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5,                          /* 72 */
//        5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6,                          /* 84 */
//        6, 6, 6, 6, 6, 6, 6, 7, 7, 7, 7, 7,                          /* 96 */
//        7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,                         /* 108 */
//        7, 7, 7, 7, 7, 7, 7, 7};                                    /* 120 */



// Logic channel - first chip/second chip
static unsigned char ChanReg[6] =  {000,001,002,004,005,006};


/* SOFTMPU: Note tracking for RA-50 */
typedef struct {
        Bit8u used;
        Bit8u next;
        Bit8u notes[MAX_TRACKED_NOTES];
} channel;

channel tracked_channels[MAX_TRACKED_CHANNELS];

static struct {
        Bitu mpuport;
        Bitu sbport;
        Bitu mcellport;
        Bitu serialport;
        Bitu status;
        Bitu cmd_len;
        Bitu cmd_pos;
        Bit8u cmd_buf[8];
        Bit8u rt_buf[8];
        struct {
                Bit8u buf[SYSEX_SIZE];
                Bitu used;
                Bitu usedbufs;
                Bitu delay;
                Bit32u start;
        } sysex;
        bool fakeallnotesoff;
        bool available;
        /*MidiHandler * handler;*/ /* SOFTMPU */
} midi;

typedef struct {
        Bit8u ch;               //channel
        Bit8u note;             //note
        Bit8u priority;         //note priority
	Bit8u active;
    Bit8u velocity;
    Bit8u effective_note;
    Bit8u attack_mixer;
    Bit8u release_mixer;
    Bit8s detune;        /* PATCH: fixed at note-on */
    Bit8u held;          /* PATCH: note-off received while sustain pedal down */
    Bit8u vib_age;       /* PATCH: ticks since note-on (vibrato delay) */
    unsigned short last_period; /* PATCH: cache, skip redundant port writes */
    Bit8u decay_left;    /* PATCH: ticks until attack->decay; 0 = sustain, 0xFF = decayed */
} mid_channel;

Bit8u chVolumes[MAX_TRACKED_CHANNELS];
static Bit8u chExpression[MAX_TRACKED_CHANNELS]; /* PATCH: CC11 */
static Bit8u chSustain[MAX_TRACKED_CHANNELS];     /* PATCH: CC64 */
static Bit8u drum_run[2];   /* PATCH: start bit currently high */
static Bit8u drum_hold[2];  /* PATCH: updates left until D4 is cleared */
static volatile Bit8u mcell_busy;
static volatile Bit8u mcell_rawbusy;   /* PATCH: 1 while the main code is inside MIDI_RawOutByte (the ring drain must not interleave with it) */
static volatile Bit8u mcell_irq;   /* PATCH: 1 while running inside the RTC interrupt handler */                 /* PATCH: IRQ/main guard */

mid_channel mcell_synth[MAX_MCELL_CHANNELS];    // MuzCell synth

unsigned short channelpitch[16];


unsigned char DrumCh[2]; // Drum channels 0..1

unsigned char DrumIdx;

/* SOFTMPU: Sysex delay is decremented from PIC_Update */
Bitu MIDI_sysex_delay;

// Note priority
Bit8u NotePriority;

/* SOFTMPU: Also used by MPU401_ReadStatus */
OutputMode MIDI_output_mode;

/* SOFTMPU: Initialised in mpu401.c */
extern QEMMInfo qemm;


/* --- TIMBRE DEFINITIONS START --- */
/* PATCH (size): one byte per timbre instead of four.
   bits 7-6 envelope: 0: off, 1: slow+hold(0,1), 2: fast+no-hold(1,0), 3: fast+hold(1,1)
   bits 5-3 filter mask D2-D0: LF(4) MF(2) HF(1)
   bit  2   use D3 (volume bit) for accents
   bits 1-0 octave shift + 1 (0: -1, 1: 0, 2: +1) */
#define TB(env,mask,d3,oct) ((Bit8u)(((env)<<6)|((mask)<<3)|((d3)<<2)|((oct)+1)))

static Bit8u current_program[16] = {0};
#define NO_TIMBRE {0, 0x00, 0, 0}

/* Native timbre from the Agat player PLAYERR (DEFAULT_TIMBRE = $15):
   HF|LF filters, fast envelope without hold, no accent. */
#define AGAT_DEFAULT_TIMBRE 0x15

static const Bit8u timbres[128] =
{

 /* 0-7: Piano */
 TB(3,0x06,0,0), /* 0 Acoustic Grand Piano */
 TB(3,0x07,0,0), /* 1 Bright Acoustic Piano */
 TB(3,0x05,0,0), /* 2 Electric Grand Piano */
 TB(3,0x07,0,0), /* 3 Honky-tonk Piano */
 TB(3,0x06,0,0), /* 4 Electric Piano 1 */
 TB(3,0x06,0,0), /* 5 Electric Piano 2 */
 TB(3,0x05,0,0), /* 6 Harpsichord */
 TB(3,0x07,0,0), /* 7 Clavinet */

 /* 8-15: Chromatic Percussion */
 TB(2,0x07,0,0), /*   8 Celesta                       mask 06->07 */
 TB(2,0x07,0,0), /*   9 Glockenspiel */
 TB(2,0x07,0,0), /*  10 Music Box                     mask 06->07 */
 TB(3,0x06,0,0), /*  11 Vibraphone */
 TB(2,0x07,0,0), /*  12 Marimba                       mask 06->07 */
 TB(2,0x07,0,0), /*  13 Xylophone */
 TB(2,0x07,0,0), /*  14 Tubular Bells                 mask 06->07 */
 TB(2,0x07,0,0), /*  15 Dulcimer */

 /* 16-23: Organ */
 TB(3,0x07,0,0), /*  16 Drawbar Organ */
 TB(3,0x07,0,0), /*  17 Percussive Organ */
 TB(3,0x06,0,0), /*  18 Rock Organ */
 TB(3,0x07,0,0), /*  19 Church Organ */
 TB(3,0x06,0,0), /*  20 Reed Organ */
 TB(3,0x06,0,0), /*  21 Accordion */
 TB(3,0x07,0,0), /*  22 Harmonica */
 TB(3,0x06,0,0), /*  23 Tango Accordion */

 /* 24-31: Guitar */
 TB(2,0x06,0,0), /*  24 Nylon Guitar */
 TB(2,0x07,0,0), /*  25 Steel Guitar */
 TB(3,0x06,0,0), /*  26 Jazz Electric Guitar */
 TB(3,0x07,0,0), /*  27 Clean Electric Guitar */
 TB(2,0x04,0,0), /*  28 Muted Electric Guitar        mask 05->04 */
 TB(3,0x07,0,0), /*  29 Overdriven Guitar */
 TB(3,0x07,0,0), /*  30 Distortion Guitar */
 TB(2,0x07,0,0), /*  31 Guitar Harmonics */

 /* 32-39: Bass */
 TB(2,0x04,1,0), /* 32 Acoustic Bass */
 TB(3,0x04,1,0), /* 33 Fingered Electric Bass */
 TB(2,0x06,1,0), /* 34 Picked Electric Bass */
 TB(3,0x06,1,0), /* 35 Fretless Bass */
 TB(2,0x07,1,0), /* 36 Slap Bass 1 */
 TB(2,0x07,1,0), /* 37 Slap Bass 2 */
 TB(3,0x06,1,0), /* 38 Synth Bass 1 */
 TB(3,0x04,1,0), /* 39 Synth Bass 2 */

 /* 40-47: Strings */
 TB(1,0x07,0,0), /*  40 Violin */
 TB(1,0x06,0,0), /*  41 Viola */
 TB(1,0x04,0,0), /*  42 Cello */
 TB(1,0x04,0,0), /*  43 Contrabass */
 TB(1,0x07,0,0), /*  44 Tremolo Strings */
 TB(2,0x07,0,0), /*  45 Pizzicato Strings */
 TB(2,0x07,0,0), /*  46 Orchestral Harp               mask 06->07 */
 TB(2,0x06,0,0), /*  47 Timpani */

 /* 48-55: Ensemble */
 TB(1,0x07,0,0), /*  48 String Ensemble 1 */
 TB(1,0x07,0,0), /*  49 String Ensemble 2 */
 TB(1,0x06,0,0), /*  50 SynthStrings 1 */
 TB(1,0x07,0,0), /*  51 SynthStrings 2 */
 TB(1,0x06,0,0), /*  52 Choir Aahs */
 TB(1,0x06,0,0), /*  53 Voice Oohs */
 TB(1,0x07,0,0), /*  54 Synth Voice */
 TB(2,0x07,0,0), /*  55 Orchestra Hit */

 /* 56-63: Brass */
 TB(3,0x07,1,0), /*  56 Trumpet */
 TB(3,0x06,1,0), /*  57 Trombone */
 TB(3,0x04,1,0), /*  58 Tuba */
 TB(3,0x05,0,0), /*  59 Muted Trumpet */
 TB(3,0x06,0,0), /*  60 French Horn */
 TB(3,0x07,1,0), /*  61 Brass Section */
 TB(3,0x07,1,0), /*  62 SynthBrass 1 */
 TB(3,0x06,1,0), /*  63 SynthBrass 2 */

 /* 64-71: Reed */
 TB(3,0x07,0,0), /*  64 Soprano Sax */
 TB(3,0x06,0,0), /*  65 Alto Sax */
 TB(3,0x06,0,0), /*  66 Tenor Sax */
 TB(3,0x06,0,0), /*  67 Baritone Sax                 mask 04->06 */
 TB(3,0x07,0,0), /*  68 Oboe                         mask 06->07 */
 TB(3,0x06,0,0), /*  69 English Horn */
 TB(3,0x06,0,0), /*  70 Bassoon                      mask 04->06 */
 TB(3,0x07,0,0), /*  71 Clarinet                     mask 06->07 */

 /* 72-79: Pipe */
 TB(3,0x07,0,0), /*  72 Piccolo */
 TB(3,0x07,0,0), /*  73 Flute                        mask 06->07 */
 TB(3,0x07,0,0), /*  74 Recorder                     mask 06->07 */
 TB(1,0x07,0,0), /*  75 Pan Flute                    mask 06->07 */
 TB(1,0x07,0,0), /*  76 Blown Bottle                 mask 06->07 */
 TB(1,0x05,0,0), /*  77 Shakuhachi */
 TB(3,0x07,0,0), /*  78 Whistle */
 TB(3,0x07,0,0), /*  79 Ocarina                      mask 06->07 */

 /* 80-87: Synth Lead */
 TB(3,0x07,0,0), /*  80 Lead 1 (Square) */
 TB(3,0x07,0,0), /*  81 Lead 2 (Sawtooth) */
 TB(3,0x07,0,0), /*  82 Lead 3 (Calliope) */
 TB(3,0x07,0,0), /*  83 Lead 4 (Chiff) */
 TB(3,0x06,0,0), /*  84 Lead 5 (Charang) */
 TB(3,0x06,0,0), /*  85 Lead 6 (Voice) */
 TB(3,0x07,0,0), /*  86 Lead 7 (Fifths) */
 TB(3,0x06,1,0), /*  87 Lead 8 (Bass + Lead) */

 /* 88-95: Synth Pad */
 TB(1,0x07,0,0), /*  88 Pad 1 (New Age) */
 TB(1,0x06,0,0), /*  89 Pad 2 (Warm) */
 TB(1,0x07,0,0), /*  90 Pad 3 (Polysynth) */
 TB(1,0x06,0,0), /*  91 Pad 4 (Choir) */
 TB(1,0x06,0,0), /*  92 Pad 5 (Bowed) */
 TB(1,0x07,0,0), /*  93 Pad 6 (Metallic) */
 TB(1,0x06,0,0), /*  94 Pad 7 (Halo) */
 TB(1,0x07,0,0), /*  95 Pad 8 (Sweep) */

 /* 96-103: Synth Effects */
 TB(1,0x07,0,0), /*  96 FX 1 (Rain)                  mask 06->07 */
 TB(1,0x07,0,0), /*  97 FX 2 (Soundtrack) */
 TB(2,0x07,0,0), /*  98 FX 3 (Crystal) */
 TB(1,0x06,0,0), /*  99 FX 4 (Atmosphere) */
 TB(1,0x07,0,0), /* 100 FX 5 (Brightness) */
 TB(2,0x07,0,0), /* 101 FX 6 (Goblins) */
 TB(1,0x06,0,0), /* 102 FX 7 (Echoes) */
 TB(2,0x07,0,0), /* 103 FX 8 (Sci-Fi) */

 /* 104-111: Ethnic */
 TB(2,0x07,0,0), /* 104 Sitar */
 TB(2,0x07,0,0), /* 105 Banjo */
 TB(2,0x07,0,0), /* 106 Shamisen */
 TB(2,0x07,0,0), /* 107 Koto */
 TB(2,0x07,0,0), /* 108 Kalimba                      mask 06->07 */
 TB(3,0x07,0,0), /* 109 Bag Pipe */
 TB(1,0x07,0,0), /* 110 Fiddle */
 TB(3,0x06,0,0), /* 111 Shanai */

 /* 112-119: Percussive */
 TB(2,0x07,0,0), /* 112 Tinkle Bell */
 TB(2,0x07,0,0), /* 113 Agogo */
 TB(2,0x06,0,0), /* 114 Steel Drums */
 TB(2,0x07,0,0), /* 115 Woodblock                    mask 06->07 */
 TB(2,0x04,1,0), /* 116 Taiko Drum */
 TB(2,0x04,0,0), /* 117 Melodic Tom */
 TB(2,0x07,0,0), /* 118 Synth Drum */
 TB(1,0x07,0,0), /* 119 Reverse Cymbal               env  2 ->1  */

 /* 120-127: Sound Effects */
 TB(2,0x07,0,0), /* 120 Guitar Fret Noise */
 TB(2,0x07,0,0), /* 121 Breath Noise                 mask 06->07 */
 TB(2,0x07,0,0), /* 122 Seashore                     mask 04->07 */
 TB(2,0x07,0,0), /* 123 Bird Tweet */
 TB(2,0x07,0,0), /* 124 Telephone Ring */
 TB(2,0x06,0,0), /* 125 Helicopter */
 TB(2,0x07,0,0), /* 126 Applause */
 TB(2,0x04,0,0)  /* 127 Gunshot */
};

#undef NO_TIMBRE

#if MCELL_TIMED_DECAY
/* Decay time in ticks by GM family (prog >> 3), used for envelope 2 timbres.
   0 = use MCELL_PLUCK_DECAY. */
static const Bit8u decay_ticks[16] = {
      0,  /*   0-7   Piano (envelope 3, see mcellDecayTicks) */
    190,  /*   8-15  Chromatic percussion (was 150) */
      0,  /*  16-23  Organ */
     50,  /*  24-31  Guitar */
     60,  /*  32-39  Bass */
     40,  /*  40-47  Strings: pizzicato / harp / timpani */
     30,  /*  48-55  Ensemble: orchestra hit */
      0,  /*  56-63  Brass */
      0,  /*  64-71  Reed */
      0,  /*  72-79  Pipe */
      0,  /*  80-87  Synth lead */
      0,  /*  88-95  Synth pad */
     60,  /*  96-103 FX */
     50,  /* 104-111 Ethnic */
     25,  /* 112-119 Percussive */
     25   /* 120-127 Sound effects */
};
#endif

/* --- TIMBRE DEFINITIONS END --- */

/* --- DRUM MAPPING TABLES START --- */
/* Flat byte tables, indices 35..59 only. No pointers, no structs. */
#define DRUM_LO 35
#define DRUM_HI 59

/* Which drum generator: 0 = channel 6 (low tone), 1 = channel 7 (noise) */
/* Index = GM note - 35:
 *   35 BD2   36 BD1   37 SideStick 38 Snare   39 Clap    40 Snare2
 *   41 LFTom 42 CHat  43 HFTom     44 PHat    45 LTom    46 OHat
 *   47 LMTom 48 HMTom 49 Crash1    50 HTom    51 Ride1   52 Chinese
 *   53 RBell 54 Tamb  55 Splash    56 Cowbell 57 Crash2  58 Vibra
 *   59 Ride2
 *
 * Measured with MCTEST (see report):
 *  drum0 value D0-2 -> tone, D3=0:  0:64  1:102  2:135  3:172
 *                                   4:225 5:254  6:279  7:309 Hz
 *        D3=1 = same loudness, about 2x longer ("boom").
 *  drum1 value 0,1,4,5 = white noise (hat), 2,3,6,7 = noise + 5.3 kHz
 *        (metallic).  D3=1 = +3.5..7 dB louder and ~40 ms longer.
 */
static const Bit8u drum_chan[25] = {
    0,0,0,1,1,1,0,1,0,1,0,1,0,0,1,0,1,1,1,1,1,1,1,1,1
};

/* Frequency select D0-D2 */
static const Bit8u drum_freq[25] = {
 /* 35 36 37 38 39 40 41 42 43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59 */
     0, 0, 7, 3, 2, 6, 0, 1, 1, 1, 2, 1, 3, 4, 3, 5, 7, 6, 3, 4, 2, 3, 6, 3, 7
};

/* Velocity threshold for accent bit D3; 0 = never accented, 1 = always */
static const Bit8u drum_acct[25] = {
 /* 35  36 37 38 39 40 41 42  43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59 */
    100,100, 0,70,70,70,80,100,80, 0,80, 1,80,80, 1,80,60, 1, 0,70, 1, 0, 1, 0,60
};
/* --- DRUM MAPPING TABLES END --- */

/* Vibrato: one LFO per MIDI channel */
static Bit8u vibrato_depth[16];
static Bit8u vibrato_phase[16];
static Bit8u legato_enabled[MAX_TRACKED_CHANNELS];

/* 20 samples, one complete 5 Hz cycle at 100 Hz update rate.
   Values are in 1/64 semitone units: +/-32 = +/-50 cents. */
static const Bit8s vibrato_wave[20] = {
     0, 10, 19, 26, 30, 32, 30, 26, 19, 10,
     0,-10,-19,-26,-30,-32,-30,-26,-19,-10
};

/* v4.54: mailbox for a protected mode port trap (DOS4GW games under HDPMI32i, see MPUPM.C). The PM stub traps ports 330h/331h itself (HDPMI port trap),
   runs the UART protocol and drops every byte written to 330h into this ring. MFC_Pump() (RTC interrupt, real mode) feeds the bytes into MIDI_RawOutByte().
   The stub finds the ring by scanning conventional memory for the signature (it is NOT stored as one literal anywhere else). Layout (little endian):
   +0 signature "IMFCPMR1", +8 head (written by the stub), +10 tail (written here), +12 lost (bytes dropped by the stub when full), +14 data[MFC_PMR_SIZE].
   Single producer / single consumer, 16 bit indexes: no locking needed. Define MFC_PM_RING in export.h (1 = on). */
#ifndef MFC_PM_RING
#define MFC_PM_RING 0
#endif
#if MFC_PM_RING
#define MFC_PMR_SIZE 512u
extern void MIDI_RawOutByte(Bit8u data);
static struct
{
    char sig[8];
    volatile unsigned int head;
    volatile unsigned int tail;
    volatile unsigned int lost;
    Bit8u buf[MFC_PMR_SIZE];
} mfc_pmr = { { 'I', 'M', 'F', 'C', 'P', 'M', 'R', '1' }, 0, 0, 0 };
static Bit8u mfc_pmr_busy = 0;

static void mfc_pmr_drain(void)         /* RTC interrupt context; at most 8 bytes per tick */
{
    unsigned int n = 0, t;
    if (mfc_pmr_busy || mcell_busy || mcell_rawbusy) return;
    mfc_pmr_busy = 1;
    while (mfc_pmr.tail != mfc_pmr.head && n < 8)
    {
        t = mfc_pmr.tail;
        MIDI_RawOutByte(mfc_pmr.buf[t]);        /* mcell_irq is 1 here: plain OUT, no QPI call */
        mfc_pmr.tail = (t + 1u) & (MFC_PMR_SIZE - 1u);
        n++;
    }
    mfc_pmr_busy = 0;
}
#endif

void _fastcall mcellReset(void)
{
   unsigned char i;
   _asm
    {
        mov  dx,midi.mcellport
        add  dx,0fh
        mov  al,80h
                        cmp     qemm.installed,1
                        jne     RUntrappedOUT
                        push    ax
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        pop     ax
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        RUntrappedOUT:
        out  dx,al      // disable GATE (turn off all channels)

        mov  cx,7       // clear 3nE-3n8 mixer control
        xor  al,al
clr_mixer:
        dec  dx
                        cmp     qemm.installed,1
                        jne     MXUntrappedOUT
                        push    ax
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        pop     ax
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        MXUntrappedOUT:
        out  dx,al

        loop clr_mixer

        mov  dx,midi.mcellport
        add  dx,3       // 1st vi53 3n3 mode reg
        mov  al,03eh
                        cmp     qemm.installed,1
                        jne     C1UntrappedOUT
                        push    ax
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        pop     ax
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        C1UntrappedOUT:
        out  dx,al
        mov  al,07eh
                        cmp     qemm.installed,1
                        jne     C2UntrappedOUT
                        push    ax
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        pop     ax
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        C2UntrappedOUT:
        out  dx,al
        mov  al,0beh
                        cmp     qemm.installed,1
                        jne     C3UntrappedOUT
                        push    ax
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        pop     ax
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        C3UntrappedOUT:
        out  dx,al

        add  dx,4       // 2nd vi53 3n3 mode reg
        mov  al,03eh
                        cmp     qemm.installed,1
                        jne     C4UntrappedOUT
                        push    ax
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        pop     ax
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        C4UntrappedOUT:
        out  dx,al
        mov  al,07eh
                        cmp     qemm.installed,1
                        jne     C5UntrappedOUT
                        push    ax
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        pop     ax
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        C5UntrappedOUT:
        out  dx,al
        mov  al,0beh
                        cmp     qemm.installed,1
                        jne     C6UntrappedOUT
                        push    ax
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        pop     ax
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        C6UntrappedOUT:
        out  dx,al

        add  dx,8       // 3nF enable GATE (turn on)
        xor  al,al
                        cmp     qemm.installed,1
                        jne     GTUntrappedOUT
                        push    ax
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        pop     ax
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        GTUntrappedOUT:
        out  dx,al
    }
        for (i=0;i<16;i++)
	{
	    channelpitch[i] = 8192;
	    vibrato_depth[i] = 0;
	    vibrato_phase[i] = 0;
	    legato_enabled[i] = 0;
	}

        for (i=0;i<MAX_MCELL_CHANNELS;i++)
        {
                mcell_synth[i].ch=0;
                mcell_synth[i].note=0;
                mcell_synth[i].priority=0;
		mcell_synth[i].active = 0;
		mcell_synth[i].effective_note = 0;
		mcell_synth[i].attack_mixer = 0;
		mcell_synth[i].release_mixer = 0;
		mcell_synth[i].velocity = 0;
		mcell_synth[i].detune = 0;
		mcell_synth[i].held = 0;
		mcell_synth[i].vib_age = 0;
		mcell_synth[i].last_period = 0;
		mcell_synth[i].decay_left = 0;
        }
        for (i=0;i<MAX_TRACKED_CHANNELS;i++)
        {
                chVolumes[i] = DEFAULT_VOLUME;
                chExpression[i] = 127;
                chSustain[i] = 0;
        }
        mcell_busy = 0;
        drum_run[0] = drum_run[1] = 0;
        drum_hold[0] = drum_hold[1] = 0;
        NotePriority = 0;
        DrumCh[0] = 0;
        DrumCh[1] = 0;
        DrumIdx = 0;
}

/* PATCH: write only the voice control register, no frequency.
   Plain OUT when called from the RTC handler (no QPI call there). */
static void mcellSetMixer(unsigned char voice, unsigned char mixer)
{
    if (voice >= MAX_MCELL_CHANNELS)
        return;
_asm
   {
                xor   bh,bh
                mov   bl,voice
                mov   dx,midi.mcellport
                add   dx,8
                add   dx,bx
                mov   al,mixer
                        cmp     qemm.installed,1
                        jne     SMixDirect
                        cmp     mcell_irq,0
                        jne     SMixDirect
                        push    bx
                        mov     bl,al
                        mov     ax,01A01h
                        call    qemm.qpi_entry
                        pop     bx
                        _emit   0A8h
        SMixDirect:
                out   dx,al
   }
}

void mcellNoteOff(unsigned char voice)
{
    if (voice >= MAX_MCELL_CHANNELS)
        return;

    mcellSetMixer(voice, mcell_synth[voice].release_mixer);
}

#if MCELL_TIMED_DECAY
/* Decay time in ticks for a new note: 0 = sustain until note-off. */
static Bit8u mcellDecayTicks(Bit8u prog_idx, Bit8u env)
{
    Bit8u dt;

    if (env == 2)
    {
        /* noise / ambience effects keep sounding */
        if (prog_idx == 121 || prog_idx == 122 ||
            prog_idx == 125 || prog_idx == 126)
            return 0;

        /* pizzicato strings: longer than harp and timpani (40-47 family) */
        if (prog_idx == 45)
            return MCELL_PIZZ_DECAY;

        dt = decay_ticks[prog_idx >> 3];
        if (dt == 0)
            dt = MCELL_PLUCK_DECAY;
        return dt;
    }

    if ((prog_idx >> 3) == 0)
        return MCELL_PIANO_DECAY;       /* piano: envelope 3, still decays */

    return 0;                           /* pads, organ, brass, leads */
}

/* Called after every note-on.  A legato note does not restart the envelope,
   so the counter keeps running - unless the voice has already decayed: then
   the attack is written again to bring it back. */
static void mcellArmDecay(Bit8u voice, Bit8u prog_idx, Bit8u env, Bit8u legato)
{
    if (legato)
    {
        if (mcell_synth[voice].decay_left != 0xFF)
            return;
        mcellSetMixer(voice, mcell_synth[voice].attack_mixer);
    }

    mcell_synth[voice].decay_left = mcellDecayTicks(prog_idx, env);
}
#endif


void mcellSound(unsigned char voice,unsigned short freq, unsigned char mixer, Bit8u amplitudeLeft,Bit8u amplitudeRight)
{
_asm
   {
                xor   bh,bh
                xor   ch,ch
                mov   bl,voice

                mov   dx,midi.mcellport
                mov   cl,ChanReg[bx]    ; bx = true channel (0 - 5)

                add   dx,cx
                mov   ax,freq
                        cmp     qemm.installed,1
                        jne     Fr1UntrappedOUT
                        push    ax                      ; PATCH: QPI call clobbers ax, keep freq high byte
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        pop     ax
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        Fr1UntrappedOUT:
                out   dx,al
                mov   al,ah
                        cmp     qemm.installed,1
                        jne     Fr2UntrappedOUT
			push ax
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
			pop 	bx
			pop ax
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        Fr2UntrappedOUT:
                out   dx,al

                mov   dx,midi.mcellport
                add   dx,8
                add   dx,bx
                mov   al,mixer
                        cmp     qemm.installed,1
                        jne     MXUntrappedOUT
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        MXUntrappedOUT:
                out   dx,al
    }
}


void mcellSetFrequency(unsigned char voice, unsigned short freq)
{
_asm
   {
                xor   bh,bh
                xor   ch,ch
                mov   bl,voice

                mov   dx,midi.mcellport
                mov   cl,ChanReg[bx]

                add   dx,cx
                mov   ax,freq
                        cmp     qemm.installed,1
                        jne     Fr1UntrappedOUT
                        cmp     mcell_irq,0             ; PATCH: no QPI call from the interrupt handler
                        jne     Fr1UntrappedOUT
			push ax
                        push    bx
                        mov     bl,al
                        mov     ax,01A01h
                        call    qemm.qpi_entry
                        pop     bx
			pop ax
                        _emit   0A8h
        Fr1UntrappedOUT:
                out   dx,al
                mov   al,ah
                        cmp     qemm.installed,1
                        jne     Fr2UntrappedOUT
                        cmp     mcell_irq,0
                        jne     Fr2UntrappedOUT
			push ax
                        push    bx
                        mov     bl,al
                        mov     ax,01A01h
                        call    qemm.qpi_entry
                        pop     bx
			pop ax
                        _emit   0A8h
        Fr2UntrappedOUT:
                out   dx,al
    }
}

static void mcellDrumRaw(unsigned char DChan,unsigned char freq)
{
_asm
   {
                mov   dx,midi.mcellport
                xor   ah,ah
                mov   al,DChan
                add   dx,0eh
                add   dx,ax
                mov   al,freq
                        cmp     qemm.installed,1
                        jne     DUntrappedOUT
                        cmp     mcell_irq,0             ; no QPI from the interrupt handler
                        jne     DUntrappedOUT
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        DUntrappedOUT:
                out   dx,al
   }
}


/* PATCH: drum retrigger.  A running drum needs its start bit (D4) low for a
   while before a new 0->1 edge is accepted: D4 is written low, the CPU spins
   (reads of port 61h take about 1 us on an AT class bus), then D4 is written
   high.  MCTEST: >= 250 us of low time gives a second hit within 3 dB of the
   first one.  D4 is cleared again by MIDI_VibratoUpdate() after
   MCELL_DRUM_HOLD updates. */
void mcellDrum(unsigned char DChan,unsigned char freq)
{
    DChan &= 1;

    if (drum_run[DChan])
    {
        mcellDrumRaw(DChan,(unsigned char)(freq & 0x0F));   /* D4 = 0 */
_asm
   {
                mov   cx,MCELL_DRUM_GAP_LOOPS
        DGap:   in    al,061h
                loop  DGap
   }
    }

    mcellDrumRaw(DChan,(unsigned char)((freq & 0x0F) | 0x10));
    drum_run[DChan] = 1;
    drum_hold[DChan] = MCELL_DRUM_HOLD;
}

void mcellDrumOff(unsigned char note)
{
    Bit8u d;

    if (DrumCh[0] == note)
        d = 0;
    else if (DrumCh[1] == note)
        d = 1;
    else
        return;                 /* PATCH: do not reset an unrelated drum */

    DrumCh[d] = 0;
    drum_run[d] = 0;
    drum_hold[d] = 0;
    DrumIdx = (Bit8u)(0x0e + d);

_asm
   {
                mov   dx,midi.mcellport
                xor   ah,ah
                mov   al,DrumIdx
                add   dx,ax
                //add dx,0eh
                xor   al,al
                        cmp     qemm.installed,1
                        jne     DUntrappedOUT
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        DUntrappedOUT:
                out   dx,al
   }
}

void mcellAllDrumOff(void)
{
    drum_run[0] = drum_run[1] = 0;
    drum_hold[0] = drum_hold[1] = 0;
_asm
   {
                mov   dx,midi.mcellport
                add   dx,0eh
                xor   al,al
                        cmp     qemm.installed,1
                        jne     DUntrappedOUT
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        DUntrappedOUT:
                out   dx,al
                
                inc dx
                        cmp     qemm.installed,1
                        jne     D2UntrappedOUT
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        D2UntrappedOUT:
                out   dx,al
   }
}
static void PlayMsg_SBMIDI(Bit8u* msg,Bitu len)
{
        /* Output a MIDI message to the hardware using SB-MIDI */
        /* Wait for WBS clear, then output a byte */
        _asm
        {
                        mov     bx,msg
                        mov     cx,len                  ; Assume len < 2^16
                        add     cx,bx                   ; Get end ptr
                        mov     dx,midi.sbport
                        add     dx,0Ch                  ; Select DSP write port
        NextByte:       cmp     bx,cx
                        je      End
        WaitWBS:        cmp     qemm.installed,1
                        jne     WaitWBSUntrappedIN
                        push    bx
                        mov     ax,01A00h               ; QPI_UntrappedIORead
                        call    qemm.qpi_entry
                        mov     al,bl
                        pop     bx
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        WaitWBSUntrappedIN:
                        in      al,dx
                        or      al,al
                        js      WaitWBS
                        mov     al,038h                 ; Normal mode MIDI output
                        cmp     qemm.installed,1
                        jne     WaitWBSUntrappedOUT
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        WaitWBSUntrappedOUT:
                        out     dx,al
        WaitWBS2:       cmp     qemm.installed,1
                        jne     WaitWBS2UntrappedIN
                        push    bx
                        mov     ax,01A00h               ; QPI_UntrappedIORead
                        call    qemm.qpi_entry
                        mov     al,bl
                        pop     bx
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        WaitWBS2UntrappedIN:
                        in      al,dx
                        or      al,al
                        js      WaitWBS2
                        mov     al,[bx]
                        cmp     qemm.installed,1
                        jne     WaitWBS2UntrappedOUT
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        WaitWBS2UntrappedOUT:
                        out     dx,al
                        inc     bx
                        jmp     NextByte

                        ; Nothing more to send
        End:            nop
        }
};

static void PlayMsg_Serial(Bit8u* msg,Bitu len)
{
        /* Output a MIDI message to a serial port */
        /* Wait for transmit register clear, then output a byte */
        _asm
        {
                        mov     bx,msg
                        mov     cx,len                  ; Assume len < 2^16
                        add     cx,bx                   ; Get end ptr
                        mov     dx,midi.serialport
        NextByte:       add     dx,05h                  ; Select line status register
                        cmp     bx,cx
                        je      End
        WaitTransmit:   cmp     qemm.installed,1
                        jne     WaitTransmitUntrappedIN
                        push    bx
                        mov     ax,01A00h               ; QPI_UntrappedIORead
                        call    qemm.qpi_entry
                        mov     al,bl
                        pop     bx
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        WaitTransmitUntrappedIN:
                        in      al,dx
                        and     al,040h                 ; Shift register empty?
                        jz      WaitTransmit
                        sub     dx,05h                  ; Select transmit data register
                        mov     al,[bx]
                        cmp     qemm.installed,1
                        jne     WaitTransmitUntrappedOUT
                        push    bx
                        mov     bl,al                   ; bl = value
                        mov     ax,01A01h               ; QPI_UntrappedIOWrite
                        call    qemm.qpi_entry
                        pop     bx
                        _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                        ; Effectively skips next instruction
        WaitTransmitUntrappedOUT:
                        out     dx,al
                        inc     bx
                        jmp     NextByte

                        ; Nothing more to send
        End:            nop
        }
};

/*
float noteToFreq(unsigned char n, unsigned short pitch) {
    float a = 440; // frequency of A (coomon value is 440Hz)
//    return (a / 32) * pow(2, (((float)n - 9) / 12));
      return a * pow(2,(((float)n-69)/12)+((int)(pitch-8192)/4096*12));
}
*/


/*
 * Calculate voice detune according to its position
 * in the currently playing chord.
 *
 * The lowest note remains unchanged.
 */
static Bit8s mcellComputeDetune(Bit8u voice)
{
    static const Bit8s detune_table[6] =
    {
//         0,  2, -2,  4, -4,  1
	 0, 3, -3, 5, -5, 2 
    };

    Bit8u i;
    Bit8u rank;

    rank = 0;

    if (voice >= MAX_MCELL_CHANNELS)
        return 0;

    if (!mcell_synth[voice].active)
        return 0;

    /*
     * Count active voices below this note.
     * Equal notes are ordered by physical voice index.
     */
    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        if (!mcell_synth[i].active || i == voice)
            continue;

        if (mcell_synth[i].effective_note <
            mcell_synth[voice].effective_note)
        {
            rank++;
        }
        else if (mcell_synth[i].effective_note ==
                 mcell_synth[voice].effective_note &&
                 i < voice)
        {
            rank++;
        }
    }

    if (rank >= 6)
        rank = 5;

    return detune_table[rank];
}

/* PATCH: detune is fixed at note-on, held notes no longer re-tune on every event */
static Bit8s mcellGetVoiceDetune(Bit8u voice)
{
    if (voice >= MAX_MCELL_CHANNELS)
        return 0;
    return mcell_synth[voice].detune;
}

static unsigned short mcellGetVoicePeriod(Bit8u voice)
{
    Bit8u ch;
    int pitch;
    int vibrato;
    int ramp;
    unsigned short period;
    unsigned short base;
    unsigned short ratio;
    unsigned short rhi;
    unsigned short rlo;

    if (voice >= MAX_MCELL_CHANNELS)
        return 0;

    if (!mcell_synth[voice].active)
        return 0;

    ch = mcell_synth[voice].ch;

    /* Pitch bend: +/-2 semitones in 1/64 semitone steps */
    pitch = ((int)channelpitch[ch] - 8192) / 64;

    /* Vibrato with delay + linear fade-in (PATCH) */
    ramp = (int)mcell_synth[voice].vib_age - VIB_DELAY_TICKS;
    if (ramp < 0) ramp = 0;
    if (ramp > VIB_RAMP_TICKS) ramp = VIB_RAMP_TICKS;

    vibrato = ((int)vibrato_wave[vibrato_phase[ch]] *
               (int)vibrato_depth[ch]) / 127;
    vibrato = (vibrato * ramp) / VIB_RAMP_TICKS;

    pitch += vibrato;
    pitch += mcellGetVoiceDetune(voice);

    if (pitch < -128)
        pitch = -128;
    else if (pitch > 127)
        pitch = 127;

    /* PATCH: period = table * ratio / 32768, rounded, clamped to 16 bit.
       Done in asm: MSC 6 long mul/shift need runtime helpers
       (_aNulmul etc.) which SoftMPU does not link. */
    base = period_table[mcell_synth[voice].effective_note];
    /* ratio = 2^(-pitch/768) in Q15 = ratio_hi[q>>4] * ratio_lo[q&15] >> 15,
       q = pitch + 128 (two 16 entry tables instead of one 256 entry table) */
    ratio = (unsigned short)(pitch + 128);
    rhi = ratio_hi[ratio >> 4];
    rlo = ratio_lo[ratio & 15];

_asm
   {
                mov     ax,rhi
                mul     rlo                     ; dx:ax = rhi * rlo
                shl     ax,1
                rcl     dx,1                    ; dx = Q15 ratio (< 2^16)
                mov     ratio,dx
                mov     ax,base
                mul     ratio                   ; dx:ax = base * ratio
                add     ax,16384                ; rounding
                adc     dx,0
                cmp     dx,8000h                ; result >= 65536 ?
                jae     PerClamp
                shl     ax,1
                rcl     dx,1                    ; dx = (dx:ax) >> 15
                cmp     dx,2
                jae     PerStore
                mov     dx,2
                jmp     short PerStore
        PerClamp:
                mov     dx,0FFFFh
        PerStore:
                mov     period,dx
   }

    return period;
}

/*
 * Update pitch without changing the control register.
 * Used by Pitch Bend and Vibrato.
 */
static void mcellUpdateVoicePitch(Bit8u voice)
{
    unsigned short period;

    period = mcellGetVoicePeriod(voice);

    if (period == 0)
        return;

    /* PATCH: skip redundant writes (less IRQ time, fewer glitches) */
    if (period == mcell_synth[voice].last_period)
        return;

    mcell_synth[voice].last_period = period;
    mcellSetFrequency(voice, period);
}


/*
 * Start a new note:
 * write frequency and attack mixer.
 */
static void mcellStartVoice(Bit8u voice)
{
    unsigned short period;

    period = mcellGetVoicePeriod(voice);

    if (period == 0)
        return;

#if MCELL_CLEAN_RELEASE
    /* PATCH: make sure D4 is low before the attack so that 0->1 is a real edge */
    mcellNoteOff(voice);
#endif

    mcell_synth[voice].last_period = period;
    mcell_synth[voice].vib_age = 0;

    mcellSound(voice,
               period,
               mcell_synth[voice].attack_mixer,
               0,
               0);
}


#define VIBRATO_UPDATE_DIV (RTCFREQ/100)
static void MIDI_VibratoUpdate_body(void)
{
    Bit8u ch;
    Bit8u i;

    static unsigned char update_counter = 0;

    /* PATCH: RTC ticks are always counted, so the tick length does not depend
       on how busy the MIDI code is.  If the main code is changing voices, the
       update is only postponed to the next RTC interrupt. */
    update_counter++;

    if (update_counter < VIBRATO_UPDATE_DIV)
        return;

    if (mcell_busy)
        return;

    update_counter -= VIBRATO_UPDATE_DIV;

    for (i = 0; i < 2; i++)
    {
        if (drum_hold[i] != 0)
        {
            drum_hold[i]--;
            if (drum_hold[i] == 0)
            {
                mcellDrumRaw(i, 0);        /* D4 low: the hit has finished */
                drum_run[i] = 0;
            }
        }
    }

    /* PATCH: note age for vibrato delay */
    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        if (!mcell_synth[i].active)
            continue;

        if (mcell_synth[i].vib_age < 250)
            mcell_synth[i].vib_age++;

#if MCELL_TIMED_DECAY
        if (mcell_synth[i].decay_left != 0 && mcell_synth[i].decay_left != 0xFF)
        {
            mcell_synth[i].decay_left--;
            if (mcell_synth[i].decay_left == 0)
            {
                mcellSetMixer(i, mcell_synth[i].release_mixer);
                mcell_synth[i].decay_left = 0xFF;
            }
        }
#endif
    }

    for (ch = 0; ch < 16; ch++)
    {
        if (vibrato_depth[ch] == 0)
            continue;

        vibrato_phase[ch]++;

        if (vibrato_phase[ch] >= 20)
            vibrato_phase[ch] = 0;

        /*
         * Update all active voices belonging to this
         * MIDI channel.
         */
        for (i = 0; i < MAX_MCELL_CHANNELS; i++)
        {
            if (mcell_synth[i].active &&
                mcell_synth[i].ch == ch)
            {
                mcellUpdateVoicePitch(i);
            }
        }
    }
}

/* Called from the RTC interrupt (INTHAND.ASM).  Everything it writes to the
   card goes out with plain OUT: QEMM QPI calls are not made from interrupt
   context. */
void MIDI_VibratoUpdate(void)
{
    mcell_irq = 1;
#if MFC_PM_RING
    mfc_pmr_drain();                    /* bytes from the protected mode port trap (MPUPM) */
#endif
    MIDI_VibratoUpdate_body();
    mcell_irq = 0;
}

static void mcellCompactPriorities(void)
{
    Bit8u old_priority[MAX_MCELL_CHANNELS];
    Bit8u i;
    Bit8u j;
    Bit8u count;

    count = 0;

    /* Save current priorities. */
    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        old_priority[i] = mcell_synth[i].priority;

        if (mcell_synth[i].active)
            count++;
    }

    /* Rebuild compact priorities: 0 = oldest note. */
    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        if (!mcell_synth[i].active)
        {
            mcell_synth[i].priority = 0;
            continue;
        }

        mcell_synth[i].priority = 0;

        for (j = 0; j < MAX_MCELL_CHANNELS; j++)
        {
            if (mcell_synth[j].active &&
                old_priority[j] < old_priority[i])
            {
                mcell_synth[i].priority++;
            }
        }
    }

    NotePriority = count;
}

static void mcellReleaseVoice(Bit8u voice)
{
    mcellNoteOff(voice);

    mcell_synth[voice].active = 0;
    mcell_synth[voice].note = 0;
    mcell_synth[voice].priority = 0;
    mcell_synth[voice].velocity = 0;
    mcell_synth[voice].held = 0;
    mcell_synth[voice].decay_left = 0;
}

/* PATCH: release every voice of a MIDI channel; sustained ones too */
static void mcellChannelOff(Bit8u midiChannel)
{
    Bit8u i;

    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        if (mcell_synth[i].active &&
            mcell_synth[i].ch == midiChannel)
        {
            mcellReleaseVoice(i);
        }
    }

    mcellCompactPriorities();

    if (midiChannel == 9)
    {
        mcellAllDrumOff();
        DrumCh[0] = 0;
        DrumCh[1] = 0;
    }
}

/* PATCH: sustain pedal up - release notes that were held by it */
static void mcellPedalUp(Bit8u midiChannel)
{
    Bit8u i;
    Bit8u any;

    any = 0;

    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        if (mcell_synth[i].active &&
            mcell_synth[i].held &&
            mcell_synth[i].ch == midiChannel)
        {
            mcellReleaseVoice(i);
            any = 1;
        }
    }

    if (any)
        mcellCompactPriorities();
}

static void mcellHandleNoteOff(Bit8u midiChannel, Bit8u note)
{
    Bit8u i;
    Bit8u voice;

    if (midiChannel == 9)
    {
        /* PATCH: drum note-off usually arrives a few ms after note-on and
           would cut the sound.  Only closed/pedal hi-hat is choked. */
        if (note == 42 || note == 44)
            mcellDrumOff(note);
        return;
    }

    voice = MAX_MCELL_CHANNELS;

    /* Find the oldest matching note that is still physically held. */
    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        if (mcell_synth[i].active &&
            !mcell_synth[i].held &&
            mcell_synth[i].note == note &&
            mcell_synth[i].ch == midiChannel)
        {
            if (voice == MAX_MCELL_CHANNELS ||
                mcell_synth[i].priority <
                mcell_synth[voice].priority)
            {
                voice = i;
            }
        }
    }

    if (voice == MAX_MCELL_CHANNELS)
        return;

    /* PATCH: sustain pedal down - keep sounding until pedal up */
    if (chSustain[midiChannel])
    {
        mcell_synth[voice].held = 1;
        return;
    }

    mcellReleaseVoice(voice);
    mcellCompactPriorities();
}

static Bit8u mcellFindLegatoVoice(Bit8u midiChannel)
{
    Bit8u i;
    Bit8u voice;
    Bit8u max_priority;

    voice = MAX_MCELL_CHANNELS;
    max_priority = 0;

    /* Find the newest active voice of this MIDI channel. */
    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        if (!mcell_synth[i].active ||
            mcell_synth[i].held ||
            mcell_synth[i].ch != midiChannel)
        {
            continue;
        }

        if (voice == MAX_MCELL_CHANNELS ||
            mcell_synth[i].priority > max_priority ||
            (mcell_synth[i].priority == max_priority &&
             i < voice))
        {
            voice = i;
            max_priority = mcell_synth[i].priority;
        }
    }

    return voice;
}

static Bit8u mcellSelectVoiceToSteal(void)
{
    Bit8u i;
    Bit8u j;
    Bit8u ch;
    Bit8u bass_voice[MAX_TRACKED_CHANNELS];
    Bit8u melody_voice[MAX_TRACKED_CHANNELS];
    Bit8u melody_note[MAX_TRACKED_CHANNELS];

    Bit8u best_voice;
    Bit8u best_score;
    Bit8u best_velocity;

    Bit8u score;
    Bit8u interval;
    Bit8u duplicate;
    Bit8u unique_pitch_class;

    /* Initialize per-channel voice tracking. */
    for (ch = 0; ch < MAX_TRACKED_CHANNELS; ch++)
    {
        bass_voice[ch] = MAX_MCELL_CHANNELS;
        melody_voice[ch] = MAX_MCELL_CHANNELS;
        melody_note[ch] = 0;
    }

    best_voice = MAX_MCELL_CHANNELS;
    best_score = 255;
    best_velocity = 127;

    /* Find the lowest note in each MIDI channel. */
    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        if (!mcell_synth[i].active)
            continue;

        ch = mcell_synth[i].ch;

        if (ch >= MAX_TRACKED_CHANNELS)
            continue;

        if (bass_voice[ch] == MAX_MCELL_CHANNELS ||
            mcell_synth[i].effective_note <
            mcell_synth[bass_voice[ch]].effective_note ||
            (mcell_synth[i].effective_note ==
             mcell_synth[bass_voice[ch]].effective_note &&
             mcell_synth[i].priority <
             mcell_synth[bass_voice[ch]].priority))
        {
            bass_voice[ch] = i;
        }
    }

    /* Find the highest note in each channel,
       excluding its bass voice. */
    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        if (!mcell_synth[i].active)
            continue;

        ch = mcell_synth[i].ch;

        if (ch >= MAX_TRACKED_CHANNELS ||
            i == bass_voice[ch])
        {
            continue;
        }

        if (melody_voice[ch] == MAX_MCELL_CHANNELS ||
            mcell_synth[i].effective_note > melody_note[ch] ||
            (mcell_synth[i].effective_note ==
             melody_note[ch] &&
             mcell_synth[i].priority <
             mcell_synth[melody_voice[ch]].priority))
        {
            melody_voice[ch] = i;
            melody_note[ch] = mcell_synth[i].effective_note;
        }
    }

    /* Evaluate every active voice. */
    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        if (!mcell_synth[i].active)
            continue;

        ch = mcell_synth[i].ch;

        if (ch >= MAX_TRACKED_CHANNELS)
            continue;

        score = 0;
        duplicate = 0;
        unique_pitch_class = 1;

        /* Check duplicated pitch classes
           within the same MIDI channel. */
        for (j = 0; j < MAX_MCELL_CHANNELS; j++)
        {
            if (i == j ||
                !mcell_synth[j].active ||
                mcell_synth[j].ch != ch)
            {
                continue;
            }

            if ((mcell_synth[i].effective_note % 12) ==
                (mcell_synth[j].effective_note % 12))
            {
                unique_pitch_class = 0;

                /* Prefer the lower octave.
                   For exact duplicates, keep the oldest note. */
                if (mcell_synth[j].effective_note <
                    mcell_synth[i].effective_note ||
                    (mcell_synth[j].effective_note ==
                     mcell_synth[i].effective_note &&
                     mcell_synth[j].priority <
                     mcell_synth[i].priority))
                {
                    duplicate = 1;
                }
            }
        }

        /* Protect the bass and melody of each channel. */
        if (i == bass_voice[ch])
        {
            score = 4;
        }
        else if (i == melody_voice[ch])
        {
            score = 3;
        }
        else
        {
            /* Protect thirds and fifths above
               the bass of the same channel. */
            if (bass_voice[ch] != MAX_MCELL_CHANNELS)
            {
                interval = (Bit8u)(
                    (mcell_synth[i].effective_note -
                     mcell_synth[bass_voice[ch]].effective_note) % 12);

                if (interval == 3 ||
                    interval == 4 ||
                    interval == 7)
                {
                    score = 2;
                }
            }

            /* Protect unique pitch classes. */
            if (unique_pitch_class && score < 2)
                score = 2;

            /* Duplicated notes are preferred victims. */
            if (duplicate)
                score = 0;
        }

        /* PATCH: notes only kept alive by the pedal go first */
        if (mcell_synth[i].held)
            score = 0;

#if MCELL_TIMED_DECAY
        /* PATCH: a voice that has already decayed is nearly silent */
        if (mcell_synth[i].decay_left == 0xFF)
            score = 0;
#endif

        /* Lowest score first.
           Then lowest velocity.
           Finally, oldest note. */
        if (best_voice == MAX_MCELL_CHANNELS ||
            score < best_score ||
            (score == best_score &&
             mcell_synth[i].velocity < best_velocity) ||
            (score == best_score &&
             mcell_synth[i].velocity == best_velocity &&
             mcell_synth[i].priority <
             mcell_synth[best_voice].priority))
        {
            best_voice = i;
            best_score = score;
            best_velocity = mcell_synth[i].velocity;
        }
    }

    return best_voice;
}


/* PATCH: note-on split out of PlayMsg_MCELL_inner (MSC 6 warning C4203:
   function too large for global optimizations) */
static void mcellHandleNoteOn(Bit8u midiChannel, Bit8u note, Bit8u velo)
{
  Bit8u i;
  Bit8u voice;
  Bit8u mixer;
  Bit8u d_idx, d_freq, d_acc;
  Bit8u prog_idx;
  int effective_note;
  Bit8u tmp_env, tmp_filt, tmp_d3;
  Bit8s tmp_oct;
  Bit8u legato_voice;
  Bit8u legato;



    if (velo != 0)
    {

        if (midiChannel == 9)
        {
	  if (note >= DRUM_LO && note <= DRUM_HI)
	    {
	        i = note - DRUM_LO;

	        d_idx  = drum_chan[i];
	        d_freq = drum_freq[i];
	        d_acc  = (drum_acct[i] != 0 && velo > drum_acct[i]) ? 1 : 0;

	    }
	    else
	    {
	        /* Safe fallback for out-of-range drum notes */
	        d_idx = 1;
	        d_freq = 1;
	        d_acc = 0;
	    }

	    mcellDrum(d_idx, (Bit8u)(d_freq | (d_acc << 3)));
	    DrumCh[d_idx] = note;

        } //midiChannel == 9
        else
        {

	legato = 0;
	legato_voice = MAX_MCELL_CHANNELS;

	/* PATCH: same key pressed again while held by the pedal - free the old voice */
	for (i = 0; i < MAX_MCELL_CHANNELS; i++)
	{
	    if (mcell_synth[i].active && mcell_synth[i].held &&
	        mcell_synth[i].ch == midiChannel &&
	        mcell_synth[i].note == note)
	    {
	        mcellReleaseVoice(i);
	    }
	}
	mcellCompactPriorities();

	/* Try to reuse an active voice on this MIDI channel. */
	if (legato_enabled[midiChannel])
	{
	    legato_voice = mcellFindLegatoVoice(midiChannel);
	}

	if (legato_voice != MAX_MCELL_CHANNELS)
	{
	    /* Legato: reuse the newest voice of this channel. */
	    voice = legato_voice;
	    legato = 1;
	}
	else
	{
	    /* Normal mode: find a free voice. */
	    voice = MAX_MCELL_CHANNELS;

	    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
	    {
	        if (!mcell_synth[i].active)
	        {
	            voice = i;
	            break;
	        }
	    }

	    if (voice == MAX_MCELL_CHANNELS)
	    {
	    	voice = mcellSelectVoiceToSteal();
		//voice = 0;
		if (voice == MAX_MCELL_CHANNELS)
		    return;
	    	mcellNoteOff(voice);

	    	mcell_synth[voice].active = 0;
	    	mcell_synth[voice].note = 0;
	    	mcell_synth[voice].priority = 0;

	    	mcellCompactPriorities();
	    }

//	    NotePriority++;
	}

	mcell_synth[voice].ch = midiChannel;
	mcell_synth[voice].note = note;
	mcell_synth[voice].active = 1;
	mcell_synth[voice].held = 0;

	if (!legato)
	{
	    mcell_synth[voice].priority = NotePriority;
	    NotePriority++;
	}

        /* PATCH: CC7 * CC11 * velocity */
        /* 16-bit only: avoid long mul/div (MSC 6 helpers not linked) */
        velo = (Bit8u)((((unsigned int)chVolumes[midiChannel] *
                         chExpression[midiChannel]) / 127U * velo) / 127U);
	mcell_synth[voice].velocity = velo;

        // --- TIMBRE PROCESSING START ---
        
	prog_idx = current_program[midiChannel] & 0x7f;

	tmp_env  = timbres[prog_idx] >> 6;
	tmp_filt = (timbres[prog_idx] >> 3) & 7;
	tmp_d3   = (timbres[prog_idx] >> 2) & 1;
	tmp_oct  = (Bit8s)(timbres[prog_idx] & 3) - 1;

	/* Placeholder guard: mixer 0 would silence the voice.
	   Fall back to the native Agat timbre. */
	if (tmp_env == 0)
	{
	    tmp_filt = AGAT_DEFAULT_TIMBRE & 0x07;        /* 0x05: HF|LF */
	    tmp_env  = (AGAT_DEFAULT_TIMBRE >> 4) & 0x03; /* 2: fast, no hold */
	}

        // Apply octave shift
	effective_note = (int)note + ((int)tmp_oct * 12);

	if (effective_note < 0) effective_note = 0;
	if (effective_note > 127) effective_note = 127;


        /* Form mixer register from timbre. */
        mixer = tmp_filt & 0x07;

        /*
         * D5 must remain enabled: tests showed that D4 alone
         * (0x10) can cause missing notes.
         *
         * envelope 1: slow + hold       -> 0x20
         * envelope 2: fast + no hold    -> 0x30 (safe compromise)
         * envelope 3: fast + hold       -> 0x30
         */
        switch (tmp_env)
        {
            case 1:
                mixer |= 0x20;
                break;

            case 2:
            case 3:
                mixer |= 0x30;
                break;

            default:
                mixer |= 0x20;
                break;
        }

#if MCELL_VEL_BRIGHTNESS
        /* PATCH: soft notes lose the HF band (if another band remains) */
        if (velo < 40 && (mixer & 0x06))
            mixer &= ~0x01;
#endif

        /* D3 is a low-frequency accent, not general volume. */
        if (velo > 90 && tmp_d3)
            mixer |= 0x08;

        // --- TIMBRE PROCESSING END ---

	mcell_synth[voice].effective_note = (Bit8u)effective_note;

	if (!legato)
	    mcell_synth[voice].detune = mcellComputeDetune(voice); /* PATCH */

	if (!legato)
	{
	    mcell_synth[voice].attack_mixer = mixer;
#if MCELL_CLEAN_RELEASE
	    mcell_synth[voice].release_mixer = mixer & 0x0F; /* PATCH: D4=D5=0 */
#else
	    mcell_synth[voice].release_mixer = mixer & 0x1F;
#endif
	}

	if (legato)
	{
	    /* Change frequency without restarting the envelope. */
	    mcellUpdateVoicePitch(voice);
	}
	else
	{
	    mcellStartVoice(voice);
	}

#if MCELL_TIMED_DECAY
	mcellArmDecay(voice, prog_idx, tmp_env, legato);
#endif

	/* PATCH: detune is fixed per voice, no global re-tune here */

        //mcell_synth[voice].volume = velo;

        } // if midichannel

    }
    else if (velo == 0) //Turn Off note
        {
		mcellHandleNoteOff(midiChannel, note);
        }
  }

static void mcellHandleController(Bit8u midiChannel, Bit8u controller, Bit8u value)
{
  Bit8u i;

    //if (controller == 0x01) setDetune(value);
    if (controller == 0x01)   /* Modulation Wheel */
    {
    	vibrato_depth[midiChannel] = value;

    	/*
     	* Update currently playing notes immediately.
     	* This also removes vibrato immediately when CC1 = 0.
     	*/
    	for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    	{
        	if (mcell_synth[i].active &&
            	mcell_synth[i].ch == midiChannel)
        	{
            		mcellUpdateVoicePitch(i);
        	}
    	}
    }
    else    
    if (controller == 0x07) //set main volume
    {
                //MasterVolume = value;
                chVolumes[midiChannel] = value;

    }
    else if (controller == 68) /* Legato Footswitch */
    {
    	legato_enabled[midiChannel] = (value >= 64) ? 1 : 0;
    }
    else if (controller == 11) /* PATCH: Expression */
    {
        chExpression[midiChannel] = value;
    }
    else if (controller == 64) /* PATCH: Sustain pedal */
    {
        if (value >= 64)
        {
            chSustain[midiChannel] = 1;
        }
        else
        {
            chSustain[midiChannel] = 0;
            mcellPedalUp(midiChannel);
        }
    }
    else if (controller == 121) /* Reset All Controllers */
    {
        chVolumes[midiChannel] = DEFAULT_VOLUME;
        chExpression[midiChannel] = 127;
        channelpitch[midiChannel] = 8192;
        vibrato_depth[midiChannel] = 0;
        vibrato_phase[midiChannel] = 0;
        chSustain[midiChannel] = 0;
        mcellPedalUp(midiChannel);

        for (i = 0; i < MAX_MCELL_CHANNELS; i++)
        {
            if (mcell_synth[i].active &&
                mcell_synth[i].ch == midiChannel)
            {
                mcellUpdateVoicePitch(i);
            }
        }
    }
    else if (controller == 120 || controller == 123) /* All Sound Off / All Notes Off */
    {
        chSustain[midiChannel] = 0;
        mcellChannelOff(midiChannel);
    }
}

static void PlayMsg_MCELL_inner(Bit8u* msg,Bitu len)
{
  Bit8u command = msg[0];
  Bit8u commandMSB  = command & 0xF0;
  Bit8u midiChannel = command & 0x0F;
  Bit8u i;

  if (commandMSB == 0x80) //Note off
  {
	mcellHandleNoteOff(midiChannel, msg[1]);
  }
  else if (commandMSB == 0x90) //Note on
  {
    mcellHandleNoteOn(midiChannel, msg[1], msg[2]);
  }
  else if (commandMSB == 0xA0) // Key pressure
  {
    //getSerialByte();
    //getSerialByte();
  }
  else if (commandMSB == 0xB0) // Control change
  {
    mcellHandleController(midiChannel, msg[1], msg[2]);
  }
  else if (commandMSB == 0xC0) // Program change
  {
	current_program[midiChannel] = msg[1] & 0x7f;
    //byte program = getSerialByte();
  }
  else if (commandMSB == 0xD0) // Channel pressure
  {
    //byte pressure = getSerialByte();
  }
  else if (commandMSB == 0xE0) // Pitch bend
  {
    channelpitch[midiChannel] =
        ((unsigned short)msg[2] << 7) | msg[1];

    /*
     * Recalculate all currently playing notes
     * on this MIDI channel.
     */
    for (i = 0; i < MAX_MCELL_CHANNELS; i++)
    {
        if (mcell_synth[i].active &&
            mcell_synth[i].ch == midiChannel)
        {
            mcellUpdateVoicePitch(i);
        }
    }
  }

/*
  for (i=0;i<MAX_MCELL_CHANNELS;i++)
    if (mcell_synth[i].note != 0)
        {
                noteVal = mcell_synth[i].volume-1;
                if (noteVal != 0)
                        {
                                cmsSetVolume(i,atten[noteVal],atten[noteVal]);
                                mcell_synth[i].volume = noteVal;
                        }
                else
                        {
                                cmsNoteOff(i);
                                mcell_synth[i].volume = 0;
                                mcell_synth[i].note = 0;
                        }
        }
*/
}

/* PATCH: IRQ-driven vibrato must not touch the voices/ports mid-message */
static void PlayMsg_MCELL(Bit8u* msg,Bitu len)
{
  mcell_busy = 1;
  PlayMsg_MCELL_inner(msg,len);
  mcell_busy = 0;
}

static void PlayMsg(Bit8u* msg,Bitu len)
{
        switch (MIDI_output_mode)
        {
        case M_MPU401:
                /* Output a MIDI message to the hardware */
                /* Wait for DRR clear, then output a byte */
                _asm
                {
                                mov     bx,msg
                                mov     cx,len                  ; Assume len < 2^16
                                add     cx,bx                   ; Get end ptr
                                mov     dx,midi.mpuport
                NextByte:       cmp     bx,cx
                                je      End
                                inc     dx                      ; Set cmd port
                WaitDRR:        cmp     qemm.installed,1
                                jne     WaitDRRUntrappedIN
                                push    bx
                                mov     ax,01A00h               ; QPI_UntrappedIORead
                                call    qemm.qpi_entry
                                mov     al,bl
                                pop     bx
                                _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                                ; Effectively skips next instruction
                WaitDRRUntrappedIN:
                                in      al,dx
                                test    al,040h
                                jnz     WaitDRR
                                dec     dx                      ; Set data port
                                mov     al,[bx]
                                cmp     qemm.installed,1
                                jne     WaitDRRUntrappedOUT
                                push    bx
                                mov     bl,al                   ; bl = value
                                mov     ax,01A01h               ; QPI_UntrappedIOWrite
                                call    qemm.qpi_entry
                                pop     bx
                                _emit   0A8h                    ; Emit test al,(next opcode byte)
                                                                ; Effectively skips next instruction
                WaitDRRUntrappedOUT:
                                out     dx,al
                                inc     bx
                                jmp     NextByte

                                ; Nothing more to send
                End:            nop
                }
                break;
        case M_SBMIDI:
                return PlayMsg_SBMIDI(msg,len);
        case M_SERIAL:
                return PlayMsg_Serial(msg,len);
        case M_CELL:
                return PlayMsg_MCELL(msg,len);
        default:
                break;
        }
};


/* SOFTMPU: Fake "All Notes Off" for Roland RA-50 */
static void FakeAllNotesOff(Bitu chan)
{
        Bitu note;
        channel* pChan;

        MIDI_note_off[0] &= 0xf0;
        MIDI_note_off[0] |= (Bit8u)chan;

        pChan=&tracked_channels[chan];

        for (note=0;note<pChan->used;note++)
        {
                MIDI_note_off[1]=pChan->notes[note];
                PlayMsg(MIDI_note_off,3);
        }

        pChan->used=0;
        pChan->next=0;
}

static void MIDI_RawOutByte_inner(Bit8u data) {
        channel* pChan; /* SOFTMPU */

        if (midi.sysex.start && MIDI_sysex_delay) {
                _asm
                {
                                ; Bit 4 of port 061h toggles every 15.085us
                                ; Use this to time the remaining sysex delay
                                mov     ax,MIDI_sysex_delay
                                mov     bx,65                   ; Assume 1kHz RTC
                                mul     bx                      ; Convert to ticks, result in ax
                                mov     cx,ax
                                in      al,061h
                                and     al,010h                 ; Get initial value
                                mov     bl,al
                TestPort:       in      al,061h
                                and     al,010h
                                cmp     al,bl
                                je      TestPort                ; Loop until toggled
                                xor     bl,010h                 ; Invert
                                loop    TestPort
                                mov     MIDI_sysex_delay,0      ; Set original delay to zero
                }
                /*Bit32u passed_ticks = GetTicks() - midi.sysex.start;
                if (passed_ticks < midi.sysex.delay) SDL_Delay(midi.sysex.delay - passed_ticks);*/ /* SOFTMPU */
        }

        /* Test for a realtime MIDI message */
        if (data>=0xf8) {
                midi.rt_buf[0]=data;
                PlayMsg(midi.rt_buf,1);
                return;
        }
        /* Test for a active sysex tranfer */
        if (midi.status==0xf0) {
                if (!(data&0x80)) {
                        /* SOFTMPU: Large sysex support */
                        /*if (midi.sysex.used<(SYSEX_SIZE-1))*/ midi.sysex.buf[midi.sysex.used++] = data;

                        if (midi.sysex.used==SYSEX_SIZE)
                        {
                                PlayMsg(midi.sysex.buf, SYSEX_SIZE);
                                midi.sysex.used = 0;
                                midi.sysex.usedbufs++;
                        }
                        return;
                } else {
                        midi.sysex.buf[midi.sysex.used++] = 0xf7;

                        if ((midi.sysex.start) && (midi.sysex.usedbufs == 0) && (midi.sysex.used >= 4) && (midi.sysex.used <= 9) && (midi.sysex.buf[1] == 0x41) && (midi.sysex.buf[3] == 0x16)) {
                                /*LOG(LOG_ALL,LOG_ERROR)("MIDI:Skipping invalid MT-32 SysEx midi message (too short to contain a checksum)");*/ /* SOFTMPU */
                        } else {
                                /*LOG(LOG_ALL,LOG_NORMAL)("Play sysex; address:%02X %02X %02X, length:%4d, delay:%3d", midi.sysex.buf[5], midi.sysex.buf[6], midi.sysex.buf[7], midi.sysex.used, midi.sysex.delay);*/
                                PlayMsg(midi.sysex.buf, midi.sysex.used); /* SOFTMPU */
                                if (midi.sysex.start) {
                                        if (midi.sysex.usedbufs == 0 && midi.sysex.buf[5] == 0x7F) {
                                            /*midi.sysex.delay = 290;*/ /* SOFTMPU */ // All Parameters reset
                                            MIDI_sysex_delay = 290*(RTCFREQ/1000);
                                        } else if (midi.sysex.usedbufs == 0 && midi.sysex.buf[5] == 0x10 && midi.sysex.buf[6] == 0x00 && midi.sysex.buf[7] == 0x04) {
                                            /*midi.sysex.delay = 145;*/ /* SOFTMPU */ // Viking Child
                                            MIDI_sysex_delay = 145*(RTCFREQ/1000);
                                        } else if (midi.sysex.usedbufs == 0 && midi.sysex.buf[5] == 0x10 && midi.sysex.buf[6] == 0x00 && midi.sysex.buf[7] == 0x01) {
                                            /*midi.sysex.delay = 30;*/ /* SOFTMPU */ // Dark Sun 1
                                            MIDI_sysex_delay = 30*(RTCFREQ/1000);
                                        } else MIDI_sysex_delay = ((((midi.sysex.usedbufs*SYSEX_SIZE)+midi.sysex.used)/2)+2)*(RTCFREQ/1000); /*(Bitu)(((float)(midi.sysex.used) * 1.25f) * 1000.0f / 3125.0f) + 2;
                                        midi.sysex.start = GetTicks();*/ /* SOFTMPU */
                                }
                        }

                        /*LOG(LOG_ALL,LOG_NORMAL)("Sysex message size %d",midi.sysex.used);*/ /* SOFTMPU */
                        /*if (CaptureState & CAPTURE_MIDI) {
                                CAPTURE_AddMidi( true, midi.sysex.used-1, &midi.sysex.buf[1]);
                        }*/ /* SOFTMPU */
                }
        }
        if (data&0x80) {
                midi.status=data;
                midi.cmd_pos=0;
                midi.cmd_len=MIDI_evt_len[data];
                if (midi.status==0xf0) {
                        midi.sysex.buf[0]=0xf0;
                        midi.sysex.used=1;
                        midi.sysex.usedbufs=0;
                }
        }
        if (midi.cmd_len) {
                midi.cmd_buf[midi.cmd_pos++]=data;
                if (midi.cmd_pos >= midi.cmd_len) {
                        /*if (CaptureState & CAPTURE_MIDI) {
                                CAPTURE_AddMidi(false, midi.cmd_len, midi.cmd_buf);
                        }*/ /* SOFTMPU */

                        if (midi.fakeallnotesoff)
                        {
                                /* SOFTMPU: Test for "Note On" */
                                if ((midi.status&0xf0)==0x90)
                                {
                                        if (midi.cmd_buf[2]>0)
                                        {
                                                pChan=&tracked_channels[midi.status&0x0f];
                                                pChan->notes[pChan->next++]=midi.cmd_buf[1];
                                                if (pChan->next==MAX_TRACKED_NOTES) pChan->next=0;
                                                if (pChan->used<MAX_TRACKED_NOTES) pChan->used++;
                                        }

                                        PlayMsg(midi.cmd_buf,midi.cmd_len);
                                }
                                /* SOFTMPU: Test for "All Notes Off" */
                                else if (((midi.status&0xf0)==0xb0) &&
                                         (midi.cmd_buf[1]>=0x7b) &&
                                         (midi.cmd_buf[1]<=0x7f))
                                {
                                        FakeAllNotesOff(midi.status&0x0f);
                                }
                                else
                                {
                                        PlayMsg(midi.cmd_buf,midi.cmd_len);
                                }
                        }
                        else
                        {
                                PlayMsg(midi.cmd_buf,midi.cmd_len);
                        }
                        midi.cmd_pos=1;         //Use Running status
                }
        }
}

/* PATCH: the main code and the ring drain (RTC interrupt) share the MIDI parser state; the flag keeps the drain out while the main code is inside */
void MIDI_RawOutByte(Bit8u data)
{
        if (mcell_irq)
        {
                MIDI_RawOutByte_inner(data);
                return;
        }
        mcell_rawbusy = 1;
        MIDI_RawOutByte_inner(data);
        mcell_rawbusy = 0;
}

bool MIDI_Available(void)  {
        return midi.available;
}

/* SOFTMPU: Initialisation */
void MIDI_Init(Bitu mpuport,Bitu mcellport,Bitu sbport,Bitu serialport,OutputMode outputmode,bool delaysysex,bool fakeallnotesoff){
        Bitu i; /* SOFTMPU */
        midi.sysex.delay = 0;
        midi.sysex.start = 0;
        MIDI_sysex_delay = 0; /* SOFTMPU */

        /* PATCH: the music cell has no SysEx buffer to protect - never delay */
        if (delaysysex==true && outputmode != M_CELL)
        {
                midi.sysex.start = 1; /*GetTicks();*/ /* SOFTMPU */
                /*LOG_MSG("MIDI:Using delayed SysEx processing");*/ /* SOFTMPU */
        }
        midi.mpuport=mpuport;
        midi.mcellport=mcellport;
        midi.sbport=sbport;
        midi.serialport=serialport;
        midi.status=0x00;
        midi.cmd_pos=0;
        midi.cmd_len=0;
        midi.fakeallnotesoff=fakeallnotesoff;
        midi.available=true;
        MIDI_output_mode=outputmode;

        /* SOFTMPU: Display welcome message on MT-32 */
//        for (i=0;i<30;i++)
//        {
//                MIDI_RawOutByte(MIDI_welcome_msg[i]);
//        }

        mcellReset();

        /* SOFTMPU: Init note tracking */
        for (i=0;i<MAX_TRACKED_CHANNELS;i++)
        {
                tracked_channels[i].used=0;
                tracked_channels[i].next=0;
        }
}

/* DOSBox initialisation code */
#if 0
class MIDI:public Module_base{
public:
        MIDI(Section* configuration):Module_base(configuration){
                Section_prop * section=static_cast<Section_prop *>(configuration);
                const char * dev=section->Get_string("mididevice");
                std::string fullconf=section->Get_string("midiconfig");
                /* If device = "default" go for first handler that works */
                MidiHandler * handler;
//              MAPPER_AddHandler(MIDI_SaveRawEvent,MK_f8,MMOD1|MMOD2,"caprawmidi","Cap MIDI");
                midi.sysex.delay = 0;
                midi.sysex.start = 0;
                if (fullconf.find("delaysysex") != std::string::npos) {
                        midi.sysex.start = GetTicks();
                        fullconf.erase(fullconf.find("delaysysex"));
                        LOG_MSG("MIDI:Using delayed SysEx processing");
                }
                std::remove(fullconf.begin(), fullconf.end(), ' ');
                const char * conf = fullconf.c_str();
                midi.status=0x00;
                midi.cmd_pos=0;
                midi.cmd_len=0;
                if (!strcasecmp(dev,"default")) goto getdefault;
                handler=handler_list;
                while (handler) {
                        if (!strcasecmp(dev,handler->GetName())) {
                                if (!handler->Open(conf)) {
                                        LOG_MSG("MIDI:Can't open device:%s with config:%s.",dev,conf);
                                        goto getdefault;
                                }
                                midi.handler=handler;
                                midi.available=true;
                                LOG_MSG("MIDI:Opened device:%s",handler->GetName());
                                return;
                        }
                        handler=handler->next;
                }
                LOG_MSG("MIDI:Can't find device:%s, finding default handler.",dev);
getdefault:
                handler=handler_list;
                while (handler) {
                        if (handler->Open(conf)) {
                                midi.available=true;
                                midi.handler=handler;
                                LOG_MSG("MIDI:Opened device:%s",handler->GetName());
                                return;
                        }
                        handler=handler->next;
                }
                /* This shouldn't be possible */
        }
        ~MIDI(){
                if(midi.available) midi.handler->Close();
                midi.available = false;
                midi.handler = 0;
        }
};


static MIDI* test;
void MIDI_Destroy(Section* /*sec*/){
        delete test;
}
void MIDI_Init(Section * sec) {
        test = new MIDI(sec);
        sec->AddDestroyFunction(&MIDI_Destroy,true);
}
#endif

/* DOSBox MIDI handler code */
#if 0
class MidiHandler;

MidiHandler * handler_list=0;

class MidiHandler {
public:
        MidiHandler() {
                next=handler_list;
                handler_list=this;
        };
        virtual bool Open(const char * /*conf*/) { return true; };
        virtual void Close(void) {};
        virtual void PlayMsg(Bit8u * /*msg*/) {};
        virtual void PlaySysex(Bit8u * /*sysex*/,Bitu /*len*/) {};
        virtual const char * GetName(void) { return "none"; };
        virtual ~MidiHandler() { };
        MidiHandler * next;
};

MidiHandler Midi_none;

/* Include different midi drivers, lowest ones get checked first for default */

#if defined(MACOSX)

#include "midi_coremidi.h"
#include "midi_coreaudio.h"

#elif defined (WIN32)

#include "midi_win32.h"

#else

#include "midi_oss.h"

#endif

#if defined (HAVE_ALSA)

#include "midi_alsa.h"

#endif
#endif /* if 0 */
