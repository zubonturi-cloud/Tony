#pragma once

#include <stdint.h>

#define MC16_TABLE

//  Prerequisite: The system clock is set to 126 MHz in board_config.c.

#ifdef MC16_TABLE
#define GPIO_CLOCK_DIVISOR (70.0f + 181.0f / 256.0f)    // GPOUT0:126MHz/70.70703125, PSG clock 1.782000 MHz (MC16 clock frequency) 
#else
#define GPIO_CLOCK_DIVISOR (123.0f + 51.0f / 256.0f)    // GPOUT0:126MHz/123.19921875, PSG clock 1.022734 MHz (Apple II Main clock frequency)
#endif

extern const uint16_t note_table[24];


