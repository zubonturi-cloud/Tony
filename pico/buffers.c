/*
 * Based on code from AppleII-VGA (https://github.com/markadev/AppleII-VGA)
 * Copyright (c) 2021-2023 Mark Aikens, David Kuder (MIT License)
 * Modified for this project.
 *
 */
 
 #include "buffers.h"

/* -----    APPLE2 VGA    ----- */  
// Shadow copy of the Apple soft-switches
volatile uint32_t soft_switches;

volatile bool soft_80col;
volatile bool soft_monochrom;

// Custom device soft-switches
volatile bool soft_scanline_emulation;
volatile bool soft_force_alt_textcolor;

// The currently programmed character generator ROM for text mode
uint16_t character_rom[256 * 8];    // Tony uses Big font

uint8_t main_memory[2 * 1024];  // Tony uses text page1 and 2 only

uint8_t *text_mainmem_page1 = main_memory + 0x0000;
uint8_t *text_mainmem_page2 = main_memory + 0x0400;

/* -----    TONY    ----- */  

// Non AppleII display function
volatile bool soft_lores_dimmer[24]= {false};   // Lores graphic brightness switch of each line(Y-coordinate / 2)

// Song Buffer and parameters (These must always be updated via the `set_song_stat_xx` functions in `song_sanity.c`)
uint8_t song_buffer[SONG_BUFFER_SIZE];
volatile uint16_t actual_song_size = 0;
uint8_t numpart = 0;                            // Number of parts in the song
uint16_t song_title_idx = 0;                    // Point to the song title within the song buffer
char current_song_path[MAX_PATH_LEN] = "";  

// Optional text data lyric_buffer
char lyric_buffer[LYRIC_BUFFER_SIZE];
