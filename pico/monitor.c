/*
-   monitor.c
-   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <stddef.h>
#include <stdio.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "buffers.h"
#include "song_sanity.h"
#include "serial.h"
#include "display.h"
#include "tusb.h"
#include "tony_io.h"
#include "tony.h"
#include "monitor.h"

/*----------------------------------------------------------

    Monitor mode

    Various memory operations within `song_buffer`

-----------------------------------------------------------*/

// Local state
static bool monitor_mode = false;
static uint16_t mon_cursor = 0;

// Clamp a 32-bit address to the valid buffer index range [0, SONG_BUFFER_SIZE - 1]
uint16_t clamp_mon_addr(uint32_t addr) {
    if (SONG_BUFFER_SIZE == 0) return 0;
    if (addr >= (uint32_t)SONG_BUFFER_SIZE) {
        return (uint16_t)(SONG_BUFFER_SIZE - 1u);
    }
    return (uint16_t)addr;
}

// Convert screen codes to printable ASCII characters
char convert_tony_to_ascii(uint8_t c) {
    if (c <= 0x1F) {
        c += 0x40;
    } else if (c < 0x60) {
        // Keep as is
    } else if (c < 0xA0) {
        c -= 0x40;
    } else if (c < 0xE0) {
        c -= 0x80;
    } else {
        c -= 0xC0;
    }

    if (c < 0x20 || c > 0x7E) {
        return '.';
    }
    return (char)c;
}

// Check whether an address lies outside the valid song data length
static inline bool is_outside_actual_song(uint32_t addr) {
    return addr >= (uint32_t)actual_song_size;
}

// Return bytes per line based on column mode (8 for 40-col, 16 for 80-col)
static uint32_t get_mon_bytes_per_line(void) {
    return soft_80col ? 16u : 8u;
}

// Dump memory range [start .. end] (inclusive) and advance mon_cursor
void dump_mon_range(uint16_t start, uint16_t end, bool wide) {
    if (SONG_BUFFER_SIZE == 0) return;

    uint32_t s = start;
    uint32_t e = end;
    if (s >= (uint32_t)SONG_BUFFER_SIZE) {
        printd("Out of range\n");
        return;
    }
    if (e >= (uint32_t)SONG_BUFFER_SIZE) {
        e = (uint32_t)SONG_BUFFER_SIZE - 1u;
    }
    if (s > e) {
        printd("Invalid range\n");
        return;
    }

    uint32_t bpl = wide ? 16u : 8u;
    uint32_t addr = s;
    bool prev_gray = soft_graytext;

    while (addr <= e) {
        uint32_t line_start = addr;
        uint32_t count = 0;

        soft_graytext = false;
        printd("\n%04X:", (unsigned)line_start);

        for (uint32_t i = 0; i < bpl; i++) {
            if (addr <= e) {
                soft_graytext = is_outside_actual_song(addr);
                printd(" %02X", song_buffer[addr]);
                addr++;
                count++;
            } else if (wide) {
                // Pad partial final line in 80-column mode so ASCII column aligns
                soft_graytext = false;
                printd("   ");
            }
        }

        if (wide) {
            soft_graytext = false;
            printd(" | ");
            for (uint32_t i = 0; i < count; i++) {
                uint32_t cur_addr = line_start + i;
                char c = convert_tony_to_ascii(song_buffer[cur_addr]);
                soft_graytext = is_outside_actual_song(cur_addr);
                printd("%c", c);
            }
        }
    }

    soft_graytext = prev_gray;
    printd("\n");

    mon_cursor = clamp_mon_addr(e + 1u);
}

// Dump a single line starting at `start`
static void dump_mon_line_at(uint16_t start) {
    if (SONG_BUFFER_SIZE == 0 || start >= (uint32_t)SONG_BUFFER_SIZE) {
        printd("Out of range\n");
        return;
    }
    uint32_t bpl = get_mon_bytes_per_line();
    uint32_t end = (uint32_t)start + bpl - 1u;
    if (end >= (uint32_t)SONG_BUFFER_SIZE) {
        end = (uint32_t)SONG_BUFFER_SIZE - 1u;
    }
    dump_mon_range(start, (uint16_t)end, soft_80col);
}

// Parse 1 to 4 hex digits into a uint16_t
static bool parse_hex_u16_1_to_4(const char *s, size_t len, uint16_t *out) {
    if (s == NULL || out == NULL || len == 0 || len > 4) return false;
    uint32_t val = 0;
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        uint8_t nib;
        if (c >= '0' && c <= '9') nib = (uint8_t)(c - '0');
        else if (c >= 'A' && c <= 'F') nib = (uint8_t)(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f') nib = (uint8_t)(c - 'a' + 10);
        else return false;
        val = (val << 4) | nib;
    }
    *out = (uint16_t)val;
    return true;
}

// Parse 1 or 2 hex digits into a byte
static bool parse_hex_byte(const char *s, uint8_t *out) {
    if (s == NULL || out == NULL) return false;
    size_t len = strlen(s);
    if (len == 0 || len > 2) return false;
    uint8_t val = 0;
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        uint8_t nib;
        if (c >= '0' && c <= '9') nib = (uint8_t)(c - '0');
        else if (c >= 'A' && c <= 'F') nib = (uint8_t)(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f') nib = (uint8_t)(c - 'a' + 10);
        else return false;
        val = (uint8_t)((val << 4) | nib);
    }
    *out = val;
    return true;
}

// Parse a 1..4 digit hex address or 'K'/'k' (last valid byte address)
static bool parse_mon_addr_token(const char *s, size_t len, uint32_t *out_addr) {
    if (s == NULL || out_addr == NULL || len == 0 || SONG_BUFFER_SIZE == 0) {
        return false;
    }

    uint32_t max_addr = (uint32_t)SONG_BUFFER_SIZE - 1u;

    if (len == 1 && (s[0] == 'K' || s[0] == 'k')) {
        uint32_t last_valid = (actual_song_size == 0) ? 0u : (uint32_t)actual_song_size - 1u;
        if (last_valid > max_addr) {
            last_valid = max_addr;
        }
        *out_addr = last_valid;
        return true;
    }

    uint16_t hex_val = 0;
    if (!parse_hex_u16_1_to_4(s, len, &hex_val)) {
        return false;
    }
    *out_addr = (uint32_t)hex_val;
    return true;
}

// Write bytes into song_buffer starting at `offset`
static bool write_song_buffer_bytes(uint16_t offset, const uint8_t *data, size_t len) {
    if (len == 0) return false;
    if ((size_t)offset >= (size_t)SONG_BUFFER_SIZE) return false;
    if (len > (size_t)SONG_BUFFER_SIZE - (size_t)offset) return false;

    memcpy(&song_buffer[offset], data, len);
    set_song_stat_edited(actual_song_size); // Just changing song_status not size
    return true;
}

// Handle "ADDR:XX YY ..." memory write command
static void handle_mem_write(const char *cmd) {
    const char *colon = strchr(cmd, ':');
    if (colon == NULL) return;

    uint16_t addr = 0;
    if (!parse_hex_u16_1_to_4(cmd, (size_t)(colon - cmd), &addr)) {
        printd("Invalid address\n");
        return;
    }

    char buf[serial_cmd_buf_SIZE];
    snprintf(buf, sizeof(buf), "%s", colon + 1);

    uint8_t bytes[40];
    size_t count = 0;

    char *tok = strtok(buf, " ");
    while (tok != NULL) {
        if (count >= sizeof(bytes)) {
            printd("Too many bytes\n");
            return;
        }
        uint8_t b = 0;
        if (!parse_hex_byte(tok, &b)) {
            printd("Invalid hex byte: %s\n", tok);
            return;
        }
        bytes[count++] = b;
        tok = strtok(NULL, " ");
    }

    if (count == 0) {
        printd("No data bytes specified\n");
        return;
    }

    if (!write_song_buffer_bytes(addr, bytes, count)) {
        printd("Out of range (max 0x%04X)\n", (unsigned)(SONG_BUFFER_SIZE - 1u));
        return;
    }

    mon_cursor = clamp_mon_addr((uint32_t)addr + (uint32_t)count);
    printd("Wrote %u bytes at %04X\n", (unsigned)count, addr);
}

// Move memory range [src_start .. src_end] (inclusive) to `dest` with overlap safety
static bool move_song_buffer_range(uint16_t dest, uint16_t src_start, uint16_t src_end) {
    if (SONG_BUFFER_SIZE == 0) return false;
    if (src_start > src_end) return false;

    uint32_t s_start = src_start;
    uint32_t s_end   = src_end;
    uint32_t dst     = dest;
    uint32_t len     = s_end - s_start + 1u;

    if (s_end >= (uint32_t)SONG_BUFFER_SIZE) return false;
    if (dst >= (uint32_t)SONG_BUFFER_SIZE) return false;
    if (len > (uint32_t)SONG_BUFFER_SIZE - dst) return false;

    if (dst == s_start) return true;

    // Copy backward when destination starts inside [s_start, s_end]
    if (dst > s_start && dst <= s_end) {
        for (uint32_t i = len; i > 0; i--) {
            song_buffer[dst + (i - 1u)] = song_buffer[s_start + (i - 1u)];
        }
    } else {
        for (uint32_t i = 0; i < len; i++) {
            song_buffer[dst + i] = song_buffer[s_start + i];
        }
    }
    set_song_stat_edited(actual_song_size); // Just changing song_status not size
    return true;
}

// Handle "DEST<SRCSTART.SRCEND" memory move command
static bool handle_mon_move(const char *line) {
    const char *lt = strchr(line, '<');
    if (lt == NULL) return false;
    if (strchr(lt + 1, '<') != NULL) return false;

    const char *src_part = lt + 1;
    const char *dot = strchr(src_part, '.');
    if (dot == NULL) return false;
    if (strchr(dot + 1, '.') != NULL) return false;

    uint16_t dest = 0;
    uint16_t src_start = 0;
    uint16_t src_end = 0;

    if (!parse_hex_u16_1_to_4(line, (size_t)(lt - line), &dest)) return false;
    if (!parse_hex_u16_1_to_4(src_part, (size_t)(dot - src_part), &src_start)) return false;
    if (!parse_hex_u16_1_to_4(dot + 1, strlen(dot + 1), &src_end)) return false;

    if (src_start > src_end) {
        error_beep();
        return true;
    }

    if (!move_song_buffer_range(dest, src_start, src_end)) {
        printd("Out of range\n");
        return true;
    }

    mon_cursor = clamp_mon_addr((uint32_t)dest);
    printd("Moved %04X.%04X -> %04X\n", src_start, src_end, dest);
    return true;
}

// Handle "L=XXXX" (set actual_song_size) and "L?" (show actual_song_size)
static bool handle_mon_length_cmd(const char *line) {
    if (strcmp(line, "L?") == 0 || strcmp(line, "l?") == 0) {
        printd("actual song size: %04X (%u)\n",
               (unsigned)actual_song_size,
               (unsigned)actual_song_size);
        return true;
    }

    if ((line[0] == 'L' || line[0] == 'l') && line[1] == '=') {
        const char *val_str = line + 2;
        if (*val_str == '\0') {
            error_beep();
            return true;
        }

        uint16_t new_len_u16 = 0;
        if (!parse_hex_u16_1_to_4(val_str, strlen(val_str), &new_len_u16)) {
            error_beep();
            return true;
        }

        uint32_t new_len = (uint32_t)new_len_u16;
        if (new_len > (uint32_t)SONG_BUFFER_SIZE) {
            printd("Out of range (max %04X)\n", (unsigned)SONG_BUFFER_SIZE);
            return true;
        }
        set_song_stat_edited(new_len);  // actual_song_size changed here
        printd("actual_song_size set to %04X (%u)\n",
               (unsigned)actual_song_size,
               (unsigned)actual_song_size);
        return true;
    }

    return false;
}

// Copy string with leading and trailing whitespace trimmed
static void trim_ws_copy(const char *src, char *dst, size_t dst_sz) {
    if (dst == NULL || dst_sz == 0) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    while (*src == ' ' || *src == '\t') src++;
    size_t len = strlen(src);
    while (len > 0 && (src[len - 1] == ' ' || src[len - 1] == '\t')) len--;
    if (len >= dst_sz) len = dst_sz - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

// Dispatch a single trimmed monitor command line
static void dispatch_mon_line(const char *line) {
    // Empty line: dump one line from mon_cursor
    if (line[0] == '\0') {
        dump_mon_line_at(mon_cursor);
        return;
    }

    // Length commands: L=XXXX / L?
    if (handle_mon_length_cmd(line)) {
        return;
    }

    // Memory write: ADDR:XX YY ...
    if (strchr(line, ':') != NULL) {
        handle_mem_write(line);
        return;
    }

    // Memory move: DEST<SRCSTART.SRCEND
    if (strchr(line, '<') != NULL) {
        if (!handle_mon_move(line)) {
            error_beep();
        }
        return;
    }

    // Range dump: ADDR1.ADDR2 (ADDR2 accepts 'K'/'k')
    const char *dot = strchr(line, '.');
    if (dot != NULL) {
        if (strchr(dot + 1, '.') != NULL) {
            error_beep();
            return;
        }

        uint32_t a1 = 0, a2 = 0;
        if (!parse_mon_addr_token(line, (size_t)(dot - line), &a1) ||
            !parse_mon_addr_token(dot + 1, strlen(dot + 1), &a2)) {
            error_beep();
            return;
        }
        if (a1 >= (uint32_t)SONG_BUFFER_SIZE) {
            printd("Out of range\n");
            return;
        }
        if (a2 >= (uint32_t)SONG_BUFFER_SIZE) {
            a2 = (uint32_t)SONG_BUFFER_SIZE - 1u;
        }
        dump_mon_range((uint16_t)a1, (uint16_t)a2, soft_80col);
        return;
    }

    // Single address dump: ADDR or 'K'/'k'
    uint32_t addr = 0;
    if (parse_mon_addr_token(line, strlen(line), &addr)) {
        if (addr >= (uint32_t)SONG_BUFFER_SIZE) {
            printd("Out of range\n");
            return;
        }
        dump_mon_line_at((uint16_t)addr);
        return;
    }

    error_beep();
}

void parse_monitor_ctrlcmd(const char *cmd, uint16_t len) {
    if (cmd == NULL) {
        clear_cmd_buf();
        printd("\n*");
        return;
    }

    // Handle control characters even when len == 0
    if ((uint8_t)cmd[0] < 0x20 && cmd[0] != '\0') {
        if (cmd[0] == '\x03') { // Ctrl-C: exit to DEFAULT mode
            clear_cmd_buf();
            monitor_mode = false;
            return;
        } else if (cmd[0] == 0x05) { // Ctrl-E: print version string
            printf(WHO_AM_I);
            clear_cmd_buf();
            printd("\n*");
            return;
        }
    }

    if (len == 0 && (uint8_t)cmd[0] < 0x20 && cmd[0] != '\0') {
        if (cmd[0] == '\x03') {
            clear_cmd_buf();
            monitor_mode = false;
            return;
        } else if (cmd[0] == 0x05) {
            printf(WHO_AM_I);
            clear_cmd_buf();
            printd("\n*");
            return;
        }
    }

    char line[serial_cmd_buf_SIZE];
    trim_ws_copy(cmd, line, sizeof(line));
    dispatch_mon_line(line);

    clear_cmd_buf();
    printd("\r*");
}

void monitor_loop(void) {
    monitor_mode = true;
    tud_task();
    printd("\n*");
    while (monitor_mode) {
        tud_task();
        check_command_input();
    }
}