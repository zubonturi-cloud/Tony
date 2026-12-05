/*
 * VGA display logic adapted from AppleII-VGA
 * Copyright (c) 2021-2023 Mark Aikens, David Kuder (MIT License)
 * Modified for this project.
 */

#include "render.h"

#include <pico/stdlib.h>
#include "buffers.h"
#include "colors.h"
#include "textfont/textfont.h"
#include "vga.h"

// ---------- render_text for Tony ----------

static uint_fast32_t text_flasher_mask = 0;
static uint64_t next_flash_tick = 0;


void update_text_flasher() {
    uint64_t now = time_us_64();
    if(now > next_flash_tick) {
        text_flasher_mask ^= 0x3fff;
        next_flash_tick = now + 250000u;
    }
}


static inline uint text_line_to_mem_offset(uint line) {
    return ((line & 0x7) << 7) + (((line >> 3) & 0x3) * 40);
}


static inline uint_fast16_t char_text_bits(uint_fast8_t ch, uint_fast8_t glyph_line) {

    // Retrieve font data (16 bytes per character: 8 x uint16_t)
    uint_fast16_t bits = character_rom[((uint_fast16_t)ch << 3) + glyph_line];

    // Bit 14 (0x4000) is the Flashing flag
    if ((ch < 0x80) && (bits & 0x4000)) {
        // Invert only the pixel leaving dimm information
        bits ^= (text_flasher_mask & 0x1555);
    }

    // Extract and return only the 14-bit pixel and color data (bits 0–13)
    return bits & 0x3FFF; 
}

void render_text() {
    vga_prepare_frame();
    // Skip 48 lines to center vertically
    vga_skip_lines(48);

    for(int line = 0; line < 24; line++) {
        render_text_line(line, soft_force_alt_textcolor);
    }
}


void render_text_line(unsigned int line, bool force_monocolor) {
    const uint32_t bg_color = (soft_monochrom | force_monocolor) ? mono_bg_color : ntsc_palette[0];
    const uint32_t fg_color = (soft_monochrom | force_monocolor) ? mono_fg_color : ntsc_palette[15];
    const uint32_t fg_dim_color = (soft_monochrom | force_monocolor) ? mono_fg_color : ntsc_palette[5];  // COLOR_D_GRAY
    uint32_t bits_to_pixelpair[16] = {
        (bg_color << 16)     | bg_color,                // 0 0 | 0 0    default | default
        (bg_color << 16)     | fg_color,                // 0 0 | 0 1    default | default

        (bg_color << 16)     | bg_color,                // 0 0 | 1 0    default | dimmed
        (bg_color << 16)     | fg_dim_color,            // 0 0 | 1 1    default | dimmed

        (fg_color << 16)     | bg_color,                // 0 1 | 0 0    default | default
        (fg_color << 16)     | fg_color,                // 0 1 | 0 1    default | default

        (fg_color << 16)     | bg_color,                // 0 1 | 1 0    default | dimmed
        (fg_color << 16)     | fg_dim_color,            // 0 1 | 1 1    default | dimmed

        (bg_color << 16)     | bg_color,                // 1 0 | 0 0    dimmed  | default
        (bg_color << 16)     | fg_color,                // 1 0 | 0 1    dimmed  | default

        (bg_color << 16)     | bg_color,                // 1 0 | 1 0    dimmed  | dimmed
        (bg_color << 16)     | fg_dim_color,            // 1 0 | 1 1    dimmed  | dimmed

        (fg_dim_color << 16) | bg_color,                // 1 1 | 0 0    dimmed  | default
        (fg_dim_color << 16) | fg_color,                // 1 1 | 0 1    dimmed  | default

        (fg_dim_color << 16) | bg_color,                // 1 1 | 1 0    dimmed  | dimmed
        (fg_dim_color << 16) | fg_dim_color,            // 1 1 | 1 1    dimmed  | dimmed
    };

    const uint line_offset = text_line_to_mem_offset(line);

    const uint8_t *page_main = text_mainmem_page1;
    const uint8_t *line_main = page_main + line_offset;

    const uint8_t *line_aux = 0;
    if(soft_80col) {
        // Read every other character from page2 in 80 column mode
        const uint8_t *page_aux = text_mainmem_page2;
        line_aux = page_aux + line_offset;
    } else {
        // else just double the pixel width in 40 column mode
        for(int i = 0; i < 16; i++) {
            bits_to_pixelpair[i] |= (THEN_EXTEND_1 | (THEN_EXTEND_1 << 16));
        }
    }

    for(uint glyph_line = 0; glyph_line < 8; glyph_line++) {
        struct vga_scanline *sl = vga_prepare_scanline();
        uint sl_pos = 0;

        // Pad 40 pixels on the left to center horizontally
        sl->data[sl_pos++] = (0 | THEN_EXTEND_7) | ((0 | THEN_EXTEND_7) << 16);  // 16 pixels
        sl->data[sl_pos++] = (0 | THEN_EXTEND_7) | ((0 | THEN_EXTEND_7) << 16);  // 16 pixels
        sl->data[sl_pos++] = (0 | THEN_EXTEND_3) | ((0 | THEN_EXTEND_3) << 16);  // 8 pixels

        for(uint col = 0; col < 40;) {
            // Grab 14 pixels x 2 bit from the next two characters. If an aux memory bank was provided (80 column mode is on)
            // then the first character comes from that, otherwise both characters just come from main memory.
            uint_fast8_t char_a = (line_aux != NULL) ? line_aux[col] : line_main[col++];
            uint_fast8_t char_b = line_main[col++];

            uint_fast32_t bits =
                ((uint_fast32_t)char_text_bits(char_b, glyph_line) << 14) | (uint_fast32_t)char_text_bits(char_a, glyph_line);

            // render each pair of bits into a pair of pixels, least significant bit first
            for(int i = 0; i < 7; i++) {
                sl->data[sl_pos] = bits_to_pixelpair[bits & 0x0F];
                sl_pos++;
                bits >>= 4;
            }
        }

        if(soft_scanline_emulation) {
            // Just insert a blank scanline between each rendered scanline
            sl->data[sl_pos++] = THEN_WAIT_HSYNC;
        } else {
            sl->repeat_count = 1;
        }
        sl->length = sl_pos;
        vga_submit_scanline(sl);
    }
}
