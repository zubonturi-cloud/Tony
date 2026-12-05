/*
 *   karaoke.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <stdio.h> 
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include "pico/stdlib.h"
#include "buffers.h"
#include "display.h"
#include "engine.h"
#include "serial.h"
#include "karaoke.h"

// ============================================================
//  Karaoke driver
// ============================================================

#define TLC_ROW_CURRENT   20   // Position where the current row is drawn
#define TLC_ROW_PREVIEW   22   // Position to draw the preview line
#define TLC_MAX_LINE_LEN  96   // Maximum number of characters per line
#define TLC_MAX_SEGMENTS  32   // Maximum number of segments per line

typedef struct {
    uint32_t tick;
    uint8_t  offset;
} tlc_segment_t;

typedef struct {
    char          text[TLC_MAX_LINE_LEN];
    uint8_t       text_len;
    uint8_t       num_segments;
    tlc_segment_t segments[TLC_MAX_SEGMENTS];
} tlc_line_t;

static tlc_line_t cur_line_data;
static tlc_line_t next_line_data;

static const char *next_line_ptr = NULL; // Pointer to the "next line to be read" within lyric_buffer
static bool cur_line_valid = false;
static bool next_line_valid = false;

static uint8_t tlc_last_bend = 0xFF;
static uint8_t tlc_active = 0;

static int16_t tlc_tick_offset = 0;   // Tick offset specified by the T line at the beginning of the file

// Apply the offset. Clamp to 0 if the result is negative
static uint32_t tlc_apply_offset(uint32_t tick) {
    int32_t v = (int32_t)tick + (int32_t)tlc_tick_offset;
    return (v < 0) ? 0 : (uint32_t)v;
}

//--------------------------------------------------
// Parsing Single-line 
//--------------------------------------------------
static bool tlc_parse_line(const char *src, tlc_line_t *out) {
    const char *p = src;
    uint32_t tick;
    char *end;

    out->text_len = 0;
    out->num_segments = 0;

    // Skip leading whitespace
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0' || *p == '\r' || *p == '\n' || *p != '<') return false;

    // Parse the leading <tick> tag
    p++;
    tick = (uint32_t)strtoul(p, &end, 10);
    if (end == p || *end != '>') return false; // Invalid if not closed with '>'
    p = end + 1; // Move to immediately after '>'

    // Register the first segment
    out->segments[0].tick = tlc_apply_offset(tick);
    out->segments[0].offset = 0;
    out->num_segments = 1;

    // Parsing of subsequent text and [tick] word tags
    while (*p != '\0' && *p != '\r' && *p != '\n') {
        if (*p == '[') {
            p++;
            tick = (uint32_t)strtoul(p, &end, 10);
            if (end == p || *end != ']') break;
            p = end + 1;
            if (out->num_segments < TLC_MAX_SEGMENTS) {
                out->segments[out->num_segments].tick = tlc_apply_offset(tick);
                out->segments[out->num_segments].offset = out->text_len;
                out->num_segments++;
            }
        } else {
            if (out->text_len < TLC_MAX_LINE_LEN - 1) {
                out->text[out->text_len++] = *p;
            }
            p++;
        }
    }
    out->text[out->text_len] = '\0';

    // Returns true if leading <tick> is there, even with no string
    return (out->num_segments > 0);
}

//--------------------------------------------------
// Parse header lines (e.g. "T-75") at the top of the buffer.
// Returns a pointer to the first non-header line.
//--------------------------------------------------
static const char *tlc_parse_header(const char *src) {
    const char *p = src;

    tlc_tick_offset = 0;

    while (*p != '\0') {
        const char *line = p;

        // Skip leading whitespace
        while (*line == ' ' || *line == '\t') line++;

        // Blank line: skip
        if (*line == '\r' || *line == '\n') {
            while (*line == '\r' || *line == '\n') line++;
            p = line;
            continue;
        }

        // Stop at the first line that isn't a T header
        if (*line != 'T') break;

        // Parse signed value (strtol accepts "-75" and "+75")
        char *end;
        long v = strtol(line + 1, &end, 10);
        if (end != line + 1) {
            if (v > INT16_MAX) v = INT16_MAX;
            if (v < INT16_MIN) v = INT16_MIN;
            tlc_tick_offset = (int16_t)v;
        }

        // Advance to the next line
        while (*line != '\0' && *line != '\r' && *line != '\n') line++;
        while (*line == '\r' || *line == '\n') line++;
        p = line;
    }
    return p;
}

//--------------------------------------------------
// Find and parse the next valid line from buffer
//--------------------------------------------------
static bool tlc_fetch_next_valid_line(tlc_line_t *out) {
    if (!next_line_ptr || *next_line_ptr == '\0') return false;

    char buf[256];

    while (*next_line_ptr != '\0') {
        size_t idx = 0;
        // Extract one line
        while (*next_line_ptr != '\0' && *next_line_ptr != '\r' && *next_line_ptr != '\n' && idx < sizeof(buf) - 1) {
            buf[idx++] = *next_line_ptr++;
        }
        buf[idx] = '\0';

        // Skip line breaks
        while (*next_line_ptr == '\r' || *next_line_ptr == '\n') next_line_ptr++;

        // Finish when success
        if (tlc_parse_line(buf, out)) {
            return true;
        }
    }
    return false;
}

//--------------------------------------------------
// Display Helper
//--------------------------------------------------
static uint8_t tlc_highlight_end(const tlc_line_t *line, uint32_t t) {
    uint8_t bend = 0;
    for (uint16_t i = 0; i < line->num_segments; i++) {
        if (line->segments[i].tick > t) break;
        bend = (i + 1 < line->num_segments) ? line->segments[i + 1].offset : line->text_len;
    }
    return bend;
}

static void tlc_advance_line(void) {
    // If there are currently being sung, conclude them
    if (cur_line_valid && cur_line_data.text_len > 0) {
        tony_show_dim_msg(0, TLC_ROW_CURRENT, cur_line_data.text, 0, cur_line_data.text_len);
    }

    // Scroll by two lines
    scroll_text_screen();
    scroll_text_screen();

    // Slide to the next line
    if (next_line_data.text_len > 0) {
        // If text exists (= a standard lyric line)
        cur_line_data = next_line_data;
        cur_line_valid = true;
    } else {
        // If the text is empty
        cur_line_valid = false;
    }

    tlc_last_bend = 0xFF;

    // Get the next line as well
    next_line_valid = tlc_fetch_next_valid_line(&next_line_data);
    
    // If the "actual lyrics text" is next, preview
    if (next_line_valid && next_line_data.text_len > 0) {
        tony_show_dim_msg(0, TLC_ROW_PREVIEW, next_line_data.text, 0, 0);
    }
}

//--------------------------------------------------
// Public API
//--------------------------------------------------

void tony_karaoke_init(void) {
    tlc_active = 0;
    cur_line_valid = false;
    next_line_valid = false;
    tlc_last_bend = 0xFF;
    tlc_tick_offset = 0; 

    if (lyric_buffer[0] == '\0') return;

    next_line_ptr = tlc_parse_header(lyric_buffer); 
    printd(" [KARAOKE] Tick offset = %d\n", tlc_tick_offset);
    // Get the beginning into next_line_data
    next_line_valid = tlc_fetch_next_valid_line(&next_line_data);
    if (!next_line_valid) return;

    tlc_active = 1;
    // Wait without rendering the preview
}

bool tony_karaoke_update(void) {
    if (!tlc_active) return false;

    uint32_t t = current_song_tick;

    // When the Tick is reached, scroll the screen to advance
    while (next_line_valid && next_line_data.segments[0].tick <= t) {
        tlc_advance_line();
    }

    // Update text highlighting for the current line
    if (cur_line_valid) {
        uint8_t bend = tlc_highlight_end(&cur_line_data, t);
        if (bend != tlc_last_bend) {
            tony_show_dim_msg(0, TLC_ROW_CURRENT, cur_line_data.text, 0, bend);
            tlc_last_bend = bend;
        }
    }

    // if there are no subsequent rows and no row currently being processed
    if (!next_line_valid && !cur_line_valid) {
        return false;
    }

    // There are still ticks to wait for
    return true;
}


void tony_karaoke_cleanup(void) {
    tlc_active = 0;
    cur_line_valid = false;
    next_line_valid = false;
    next_line_ptr = NULL;
    tlc_tick_offset = 0;
}