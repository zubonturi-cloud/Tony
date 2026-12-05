#pragma once

#include <stdint.h>
#include <stdbool.h>


enum {
    SOFTSW_TEXT_MODE = 0x01,
    SOFTSW_MIX_MODE = 0x02,
    SOFTSW_HIRES_MODE = 0x04,
    SOFTSW_MODE_MASK = 0x07,
    SOFTSW_PAGE_2 = 0x08,
};

extern volatile uint32_t soft_switches;
extern volatile bool soft_80col;
extern volatile bool soft_monochrom;

extern volatile bool soft_scanline_emulation;
extern volatile bool soft_force_alt_textcolor;

#define CHARACTER_ROM_SIZE 4096 // Tony uses Big font

extern uint16_t character_rom[8 * 256];

extern uint8_t *text_mainmem_page1;
extern uint8_t *text_mainmem_page2;

// ---------- Tony ----------

#define MIX_MODE_LINE 18                    // mix mode LORES V= 36DOT(18Lines) + 6LINE TEXT
extern volatile bool soft_lores_dimmer[24]; // Lores graphic brightness switch of each line(Y-coordinate)

#define SONG_BUFFER_SIZE 0x7000             // 28,672 byte max
#define MAX_PATH_LEN 65                     // Maximum path length (including NULL)
extern uint8_t song_buffer[SONG_BUFFER_SIZE];
extern volatile uint16_t actual_song_size;
extern uint8_t numpart;                     // Number of parts in the song
extern uint16_t song_title_idx; 
extern char current_song_path[MAX_PATH_LEN];

#define LYRIC_BUFFER_SIZE 0x2000            // 8,192 byte max
extern char lyric_buffer[LYRIC_BUFFER_SIZE];