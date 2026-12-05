/*
 *   note_table.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include "note_table.h"

#ifdef MC16_TABLE
//
// Ideal Clock frequency: ALF MC16, 1.782000 MHz 
// GPIO_CLOCK_DIVISOR (70.0f + 181.0f / 256.0f)=70.70703125
// PSG internal frequency divider 1/16 = 111,375.062151
// Quartertonal Pitch table, 24TET
//
const uint16_t note_table[24] = {
    0x0FD2,     // A0
    0x0F5F,
    0x0EEF,     // A#0
    0x0E82,
    0x0E19,     // B0
    0x0DB2,
    0x0D4E,     // C0
    0x0CED,
    0x0C8F,     // C#0
    0x0C33,
    0x0BDB,     // D0
    0x0B84,
    0x0B30,     // D#0
    0x0ADF,
    0x0A90,     // E0
    0x0A43,
    0x09F8,     // F0
    0x09AF,
    0x0969,     // F#0
    0x0924,
    0x08E1,     // G0
    0x08A1,
    0x0862,     // G#0
    0x0825
};

#else

// Ideal Clock frequency: Apple II Main clock, 1.022727 MHz
// GPIO_CLOCK_DIVISOR (123.0f + 51.0f / 256.0f) = 123.001992
// PSG Clock INPUT = 1.022734 MHz
// PSG internal frequency divider 1/16 = 63,920.859888
//
// Quartertonal Pitch table, 24TET
//
const uint16_t note_table[24] = {
    0x0915,     // A0
    0x08D3,
    0x0892,     // A#0
    0x0854,     
    0x0817,     // B0
    0x07DC,
    0x07A3,     // C0
    0x076B,
    0x0735,     // C#0
    0x0701,
    0x06CD,     // D0
    0x069C,
    0x066C,     // D#0
    0x063D,
    0x060F,     // E0
    0x05E4,
    0x05B8,     // F0
    0x058F,
    0x0566,     // F#0
    0x053F,
    0x0518,     // G0
    0x04F4,
    0x04CF,     // G#0
    0x04AD
};

#endif