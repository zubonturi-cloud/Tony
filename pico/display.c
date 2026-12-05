/*
 *   display.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "tony.h"
#include "direct.h"
#include "display.h"
#include "buffers.h"

// Apple II TEXT (and LORES) VRAM address offset
// (TONY uses text page 1 only in Mixed mode, and text page 1 and 2 in Text mode)
const uint16_t text_offset[24] = {
0x000, 0x080, 0x100, 0x180, 0x200, 0x280, 0x300, 0x380,     // Line 0-7 
0x028, 0x0A8, 0x128, 0x1A8, 0x228, 0x2A8, 0x328, 0x3A8,     // Line 8-15
0x050, 0x0D0, 0x150, 0x1D0, 0x250, 0x2D0, 0x350, 0x3D0      // Line 16-23
};

const char apple2_A0[2] = {0xA0, '\0'};     // Space on VRAM

// Global
volatile bool show_advertise = false;       // announcement message protect flag
volatile bool soft_graytext = false;        // gray character flag for ascii_to_tony

// Local
static uint8_t cur_x = 0;           // Cursor x position
static uint8_t cur_y = 23;          // Cursor y position

//  ALF like display
static uint8_t scroll_base[9];      // X pos where the octave reference point is displayed
static uint8_t block_pos_x[9];      // X pos of the previously drawn block

//---------- Fundamental display functions ----------

static uint8_t ascii_to_dimmed(uint8_t c){
    if (c<0x20){                // 0x00..0x1F       (Control)
        return 0xDF;
    } else if (c<0x40){         // 0x20..0x3F       (Symbols and Numbers)
        return c;               //  as it is
    } else if (c<0x60){         // 0x40..0x5F       (Captal Letters)
        return c - 0x40;        //  to 0x00..1F
    } else if (c<0x80){         // 0x60..0x7F       (lower case)
        return c + 0x80;        //  to 0xE0..0xFF
    } else { // 80..FF
        return 0xDF;
    }
}

static uint8_t ascii_to_normal(uint8_t c){
    if (c<0x20){                // 0x00..0x1F       (Control)
        return 0xDF;
    } else if (c<0x40){         // 0x20..0x3F       (Symbols and Numbers)
        return c + 0x80;        //  to 0xA0..0xBF
    } else if (c<0x60){         // 0x40..0x5F       (Captal Letters)
        return c + 0x40;        //  to 0x80..9F
    } else if (c<0x80){         // 0x60..0x7F       (lower case)
        return c + 0x60;        //  to 0xC0..0xDF
    } else { // 80..FF
        return 0xDF;
    }
}

static uint8_t ascii_to_tony(uint8_t c){
    if (!soft_graytext){    // Normal char
        return ascii_to_normal(c);
     } else {               // Gray char
        return ascii_to_dimmed(c);
    }
}

// In TEXT mode, in addition to the standard 40-column display, 
// an 80-column display using PAGE2 VRAM is supported. 
// While the Apple II typically utilizes a separate memory bank 
// for its 80-column display, Tony uses PAGE2 in place of AUX 
// RAM for this purpose.

static void scroll_40col_text(){
    if (soft_switches == SOFTSW_TEXT_MODE){
        for (uint16_t y = 1; y < 24; y++) {
            for (uint16_t x = 0; x < 40; x++) {
                text_mainmem_page1[text_offset[y - 1] + x] = text_mainmem_page1[text_offset[y] + x];
            }
        }
    } else if (soft_switches == SOFTSW_MIX_MODE){
        for (uint16_t y = 21; y < 24; y++) {
            for (uint16_t x = 0; x < 40; x++) {
                text_mainmem_page1[text_offset[y - 1] + x] = text_mainmem_page1[text_offset[y] + x];
            }
        }
    }    
    for (int16_t x=0; x<40; x++){   // Clr the last line
        text_mainmem_page1[text_offset[23] + x] = 0xA0;
    }
}

static void scroll_80col_text(){
    if (soft_switches == SOFTSW_TEXT_MODE){
        for (uint16_t y = 1; y < 24; y++) {
            for (uint16_t x = 0; x < 40; x++) {
                text_mainmem_page1[text_offset[y - 1] + x] = text_mainmem_page1[text_offset[y] + x];
                text_mainmem_page2[text_offset[y - 1] + x] = text_mainmem_page2[text_offset[y] + x];
            }
        }
    } else if (soft_switches == SOFTSW_MIX_MODE){
        for (uint16_t y = 21; y < 24; y++) {
            for (uint16_t x = 0; x < 40; x++) {
                text_mainmem_page1[text_offset[y - 1] + x] = text_mainmem_page1[text_offset[y] + x];
                text_mainmem_page2[text_offset[y - 1] + x] = text_mainmem_page2[text_offset[y] + x];
            }
        }
    }    
    for (int16_t x=0; x<40; x++){   // Clr the last line
        text_mainmem_page1[text_offset[23] + x] = 0xA0;
        text_mainmem_page2[text_offset[23] + x] = 0xA0;
    }
}

void scroll_text_screen(){
    if (soft_80col){
        scroll_80col_text();
    } else {
        scroll_40col_text();
    }
}

void clear_text_screen() {
    // Set TEXT mode and clear text area
    soft_switches = SOFTSW_TEXT_MODE;               // TEXT mode, PAGE 1
    for (uint16_t y = 0; y < 24; y++) {
        if (!show_advertise || y != 19){            // leave it there
            for (uint16_t x = 0; x < (soft_80col ? 80 : 40); x++) {
                tony_show_msg(x, y, apple2_A0);     // Space character
            }
        }
    }
}

// A helper function for writing to VRAM by specifying a 
// logical X-coordinate (0–79 or 0–39) and a character
static void write_vram_char(uint8_t x, uint8_t y, uint8_t val) {
    if (y >= 24) return;

    if (soft_80col) {
        // 80-character mode: 
        // Toggle between PAGE1 and PAGE2 (acting as an auxiliary page) 
        // based on whether the value is even or odd
        // Convert the logical X-coordinate (0–79) into the physical 
        // X-coordinate (0–39) for the respective page
        uint16_t offset = text_offset[y] + (x >> 1);
        if (x & 1) {
            // Odd-numbered digits -> PAGE1
            text_mainmem_page1[offset] = val;
        } else {
            // Even-numbered digits -> PAGE2
            text_mainmem_page2[offset] = val;
        }
    } else {
        // 40-character mode:
        // Use only PAGE1 (x is 0-39)
        if (x < 40) {
            text_mainmem_page1[text_offset[y] + x] = val;
        }
    }
}

static uint8_t read_vram_char(uint8_t x, uint8_t y) {
    if (y >= 24) return 0xA0;

    if (soft_80col) {
        uint16_t offset = text_offset[y] + (x >> 1);
        return (x & 1) ? text_mainmem_page1[offset] : text_mainmem_page2[offset];
    } else {
        return (x < 40) ? text_mainmem_page1[text_offset[y] + x] : 0xA0;
    }
}

// display message at x, y with normal brightness
void tony_show_msg(uint8_t x, uint8_t y, const char *str) {
    uint8_t c;
    if (x >= (soft_80col ? 80 : 40) || y >= 24) { return; } // Out of bounds

    while (*str && x < (soft_80col ? 80 : 40)) {
        c = (*str++);
        write_vram_char(x++, y, ascii_to_normal(c));
    }
}

// display message at x, y with positional mixed dimmed character (for Karaoke)
void tony_show_dim_msg(uint8_t x, uint8_t y, const char *str, uint8_t bstart, uint8_t bend) {
    uint8_t c;
    uint8_t pos = 0;

    if (y >= 24) { return; }

    while (*str && x < (soft_80col ? 80 : 40)) {
        c = *str++;

        // Normal if within the specified range (bstart <= pos < bend); otherwise, dimmed
        if (pos >= bstart && pos < bend) {
            write_vram_char(x, y, ascii_to_normal(c));
        } else {
            write_vram_char(x, y, ascii_to_dimmed(c));
        }

        x++;
        pos++;
    }
}

// While the original Apple II's Lo-Res mixed-mode screen consists of a 40x40 dot plus
// four lines of text, TONY uses a 36-dot vertical area plus six lines of text.
// The two additional lines of text are displayed more dimly than the original text mode.
// Also, the brightness of the Lo-Res graphics area can be reduced on a line-by-line 
// using the soft_lores_dimmer[] settings.
// These changes were made to render_lores.c, colors.c and rendar_text.c.

void clear_mixed_screen(bool all_text) {
    // Set MIXED mode and clear lores graphics area
    soft_80col = false;                 // Force 40-column mode
    soft_switches = SOFTSW_MIX_MODE;    // LOW-RES Mixed mode, PAGE 1
    for (uint16_t y = 0; y < MIX_MODE_LINE; y++) {
        for (uint16_t x = 0; x < 40; x++) {
            put_lores_block(x, y, LORES_BLACK);
        }
    }
    // Clear text area
    int from_line = MIX_MODE_LINE;
    if (!all_text){
        from_line+=2;
    }
    for (uint16_t y = from_line; y < 24; y++) {
        for (uint16_t x = 0; x < 40; x++) {
            tony_show_msg(x, y, apple2_A0);       // Space character
        }
    }
}

//---------- with cursor control ----------

void show_cursor(){ // make character under the cursour flash
    uint8_t c = read_vram_char(cur_x, cur_y);
    if ((c>=0x80) && (c<=0xBF)){
        c-=0x40;
    }
    write_vram_char(cur_x, cur_y, c);
}

void hide_cursor(){
    uint8_t c = read_vram_char(cur_x, cur_y);
    if ((c>=0x40) && (c<=0x7F)){
        c+=0x40;
    }
    write_vram_char(cur_x, cur_y, c);
}

static void tony_newline(){
    cur_x = 0;
    cur_y++;
    if (cur_y > 23){
        scroll_text_screen();
        cur_y = 23;
    }
}

static void tony_putc(const uint8_t c) {
    const uint8_t cols = soft_80col ? 80 : 40;

    hide_cursor();
    if (cur_x >= cols) { cur_x = (uint8_t)(cols - 1u); }
    if (cur_y >= 24) { cur_y = 23; }

    if (c == '\n') {
        tony_newline();
    } else if (c == '\t') {
        uint8_t next_x = (uint8_t)((cur_x + 8u) & (uint8_t)~7u);
        if (next_x >= cols) {
            tony_newline();
        } else {
            while (cur_x < next_x) {
                write_vram_char(cur_x, cur_y, ascii_to_tony(' '));
                cur_x++;
            }
        }
    } else if (c == '\b' || c == 127) {
        if (cur_x == 1) {
            tony_newline();
            write_vram_char(cur_x, cur_y, ascii_to_tony(prompt_char));
            cur_x = 1;
        } else if (cur_x > 1) {
            cur_x--;
            write_vram_char(cur_x, cur_y, ascii_to_tony(' ')); // overwrite with white space
        }
    } else if ((c >= 0x20) && (c <= 0x7F)) {
        write_vram_char(cur_x, cur_y, ascii_to_tony(c));
        cur_x++;
        if (cur_x >= cols) {
            cur_x = 0;
            cur_y++;
            if (cur_y > 23) {
                scroll_text_screen();
                cur_y = 23;
            }
        }
    }
    show_cursor();
}

void tony_echo(const uint8_t c){
    if (!command_echo) { return; }
    tony_putc(c);
}

void tony_print(const char *str){
    while (*str) {
        tony_echo(*str++);
    }
}

// ---------- Display routines for synthesizer ----------

// The synthesizer screen uses a 40-dot (40-column) horizontal display, 
// similar to standard LORES graphics; the 80-column mode is not used.
// However, in "Tony," modifications have been made to the vertical 
// dimensions and brightness controls.

// soft_lores_dimmer[24] controls the LO-RES Graphic brightness of the 24 
// lines individually. The original Apple II does not have this feature
void set_gray_attrib(uint8_t part, bool mute) {
    int part_y = part<<1;
    soft_lores_dimmer[part_y] = mute;  // show part mute status on display
    soft_lores_dimmer[part_y+1] = mute;
}

// End of protected period
static int64_t one_shot_callback(alarm_id_t id, void *user_data) {
    show_advertise  = false;    // leave the message without protection,
    return 0;                   //  means it can be overwritten by other messages
}

// Displaying a sign with protection duration
//  Caution:This function supports 40-column mode only.
void avertise_message(const char *src, uint16_t duration, bool dim){
    show_advertise = true;      // announcement message protect flag = true;
    for (int x=0; x<40; x++){   // Clr the line19
        text_mainmem_page1[text_offset[18] + x] = 0xA0;
    }
    if (dim) {
        tony_show_dim_msg(0, 18, src, 0, 0);
    } else {    
        tony_show_msg(0, 18, src);
    }
    add_alarm_in_ms(duration, one_shot_callback, NULL, true);
}

// The graphical display during playback mimics the distinctive screen of the ALF.
// In the Apple II’s LORES graphics mode, two vertical bricks correspond to a single
// byte in VRAM; On the ALF screen, operations are performed in block units that are
// twice the height, which enables high-speed processing.

// Double sized stacked LORES graphic block
void put_lores_block(uint8_t x, uint8_t y, uint8_t color) {
    if (x >= 40 || y >= 24) { return; } // Out of bounds

    text_mainmem_page1[text_offset[y] + x] = color;
}

// When frequency is represented on the horizontal axis, a width of 40 dots allows 
// for only a very limited range. To address this, ALF employs a technique that 
// involves shifting the reference point—or marker—for each octave.
// The octave reference point, indicated by a yellow dot on the blue bar, is C3;
// If a note falls outside the visible range, the display position shifts by one 
// octave to keep the note within the viewable area as much as possible.
// The reference point is not displayed if it exceeds the tracking range.

// Draw octave reference point (yellow dot)
static void mark_octave_pos(uint8_t part) {
    int16_t x = 39 - scroll_base[part];

    if (x >= 0 && x < 40) { // Draw only if no borrow and within the range of 0 to 39
        put_lores_block((uint8_t)x, (part * 2) + 1, LORES_YELLOW);
    }
}

// Delete octave reference point
static void erase_octave_pos(uint8_t part) {
    int16_t x = 39 - scroll_base[part];
    
    if (x >= 0 && x < 40) {
        put_lores_block((uint8_t)x, (part * 2) + 1, LORES_BLUE);
    }
}

void init_note_display(uint8_t numpart){
    for (uint8_t part = 0; part < numpart; part++){
        for (uint16_t x = 0; x < 40; x++){
            put_lores_block(x, part * 2, LORES_BLACK);
            put_lores_block(x, (part * 2) + 1, LORES_BLUE);  
        }
        block_pos_x[part] = 0;  // reset previous block position
        scroll_base[part] = 24; // and octave ref position
        mark_octave_pos(part);
    }
}

// Update the block position according to the pitch
void update_block_position(uint8_t part, uint16_t pitch) {
    if (part >= 9) return;

    put_lores_block(block_pos_x[part], part * 2, LORES_BLACK);  // Clear the previous block
    erase_octave_pos(part);                                     // Clear previous reference points

    uint8_t target_pos = (uint8_t)(pitch >> 1); // target_pos

    while (1) {
        // Relative position calculation
        uint8_t relative_x = target_pos - scroll_base[part];

        if (target_pos < scroll_base[part]) { // No borrow
            // Over the left edge of the screen
            scroll_base[part] -= 12; // Could be wrap around
        } 
        else if (relative_x >= 40) {
            // Over the right edge of the screen
            scroll_base[part] += 12;
        } 
        else {
            // within the screen
            break;
        }
    }

    // Update the block's X pos
    block_pos_x[part] = target_pos - scroll_base[part];
    
    // Update the reference dot
    mark_octave_pos(part);
}

// The block color changes according to the volume at any given moment
void update_block_color(uint8_t part, uint8_t loudness) {
    if (part >= 9) {
        return; // Invalid part
    }
    // use upper 4 bits of loudness as color of upper and lower blocks
    int8_t new_block_color = (loudness & 0xf0) | (loudness >> 4);  
    put_lores_block(block_pos_x[part], part * 2, new_block_color);
}

// ALF files include a 160-character (40 characters × 4 lines) title screen, 
// the contents of which are displayed during playback
void show_title(uint16_t title_offset) {
    if (title_offset + 160 >  SONG_BUFFER_SIZE) {
        return;
    }
    const uint8_t *title = &song_buffer[title_offset];
    for (uint16_t y = 0; y < 4; y++) {
        for (uint16_t x = 0; x < 40; x++) {
            put_lores_block(x, y+20, title[y * 40 + x]);    // repurposing graphics functions for text
        }
    }
}
