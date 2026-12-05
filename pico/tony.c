/*
 *   tony.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "hardware/spi.h"
#include "pico/stdio.h"
#include "pico/stdlib.h"
#include "hw_config.h"
#include "board_config.h"
#include "tusb.h"
#include "file_handler.h"
#include "buffers.h"
#include "colors.h"
#include "serial.h"
#include "picker.h"
#include "display.h"
#include "direct.h"
#include "player.h"
#include "engine.h"
#include "song_sanity.h"
#include "msc_callback.h"
#include "monitor.h"
#include "tony_io.h"
#include "tony.h"

// These definitions must match the contents of hwconfig.c.
#define SD_MISO_PIN 12  // spi.miso_gpio
#define SD_SCK_PIN 14   // spi.sck_gpio
#define SD_MOSI_PIN 15  // spi.mosi_gpio
#define SD_CS_PIN 13    // spi_if.ss_gpio

/*
    Tony: The Automatic Playing Synthesizer

    This system uses a powerful Raspberry Pi Pico to play back 
    music data originally created for Apple II Music synthesizer, 
    using authentic sound hardware—without requiring an actual 
    Apple II computer. 

    It also generates an Apple II-style LORES visual display 
    via VGA simultaneously.
    
*/

// Global
debug_print_t debug_print = DEBUG_PRINT_SERIAL; // Debug output switch
volatile char prompt_char = ']';                // Simulated AppleII prompt character
volatile bool command_echo = true;              // need to echo back on the screen or not

// Local
static ButtonEvent g_button;
static FRESULT g_fr;
static debug_print_t saved_debug_print = DEBUG_PRINT_SERIAL; // Saved debug output switch for temporary changes

// Select temporary output destination
static void screen_only(){
    saved_debug_print = debug_print;
    debug_print = DEBUG_PRINT_SCREEN;
    return; 
}

static void serial_only(){
    saved_debug_print = debug_print;
    debug_print = DEBUG_PRINT_SERIAL;
    return; 
}

static void recover_debug_print(){
    debug_print = saved_debug_print;
    return; 
}

//  Help message
/*
   Optional: TONY_USE_CHMOD enables LOCK and UNLOCK commands.
   Requires setting FF_USE_CHMOD to 1 in lib/no-OS-FatFS/src/include/ffconf.h
   (fork carlk3/no-OS-FatFS-SD-SDIO-SPI-RPi-Pico if pushing submodule changes).
 */
//#define TONY_USE_CHMOD

static const char * HELP_MSG= {
    "\n"
    "LIST OF AVAILABLE COMMANDS\n"
    "\n"
    " TEXT\n"
    " ECHO / NOECHO\n"
    " DEBUG / NODEBUG\n"
    " LIST\n"
    " DUMP\n"
    " ENVELOPE\n"
    " RECX\n"
    " RECB\n"
    " PLAY\n"
    " CATALOG [path]\n"
    " LOAD <filepath>\n"
    " SAVE <filepath>\n"
#ifdef TONY_USE_CHMOD
    " LOCK <filepath>\n"
    " UNLOCK <filepath>\n"
#endif    
    " CHECK\n"
    " MON\n"
    " RUN DIRECT\n"
    " RUN AUTOPLAY\n"
    " HELP\n"
};

// Direct control from USB serial
static void go_direct_mode(){
    // Unmount the local FatFS before entering direct mode
    unmount_SD();
    set_command_handler(parse_direct_ctrlcmd);
    prompt_char = '>';
    direct_loop();
    prompt_char = ']';
    set_command_handler(parse_tony_ctrlcmd);
    mount_SD(); // Re-mount the SD card on local FatFS
}

// Monitor mode
static void go_monitor_mode(){
    // Unmount the local FatFS before entering direct mode
    unmount_SD();
    set_command_handler(parse_monitor_ctrlcmd);
    prompt_char = '*';
    monitor_loop();
    prompt_char = ']';
    set_command_handler(parse_tony_ctrlcmd);
    mount_SD(); // Re-mount the SD card on local FatFS
}

// ALF file auto play mode
static void go_auto_play() {
    // Mount the SD card and start the picker loop
    g_fr = mount_SD();
    if (g_fr == FR_OK) {
        debug_print = DEBUG_PRINT_SERIAL;
        set_command_handler(parse_player_ctrlcmd);
        picker_loop();  // picker calls player->Engine->driver
        // Keep the SD card mounted after the picker loop ends
        set_command_handler(parse_tony_ctrlcmd);
        debug_print = DEBUG_PRINT_ALL;
    }
}

static void dump_envelope(){
    printd(" Part  ATTACK   VOLUME    DECAY  SUSTAIN  RELEASE      GAP\n");
    for (int i = 0; i < numpart; i++){
        printd("   %d    %5d    %5d    %5d    %5d    %5d    %5d\n", i, parts[i].attack_rate, parts[i].volume_setting, parts[i].decay_setting, parts[i].sustain_setting, parts[i].release_rate, parts[i].gap);
    }
    printd("\n");
}

#define COMMANDS_PER_LINE 7 // Number of instructions displayed per line

static void pline(uint8_t bef, uint8_t aft){
    if (bef > 0){
        for (int i = 0; i < bef; i++){ printd("\n"); }
    }
    printd("______");
    for (int i = 0; i < COMMANDS_PER_LINE ; i++){
        printd("__________");
    }
    if (aft > 0){
        for (int i = 0; i < aft; i++){ printd("\n"); }
    }
}

// Helper function to Byte-by-byte dump
static void dump_gap(uint16_t start, uint16_t end){
    if (start >= end) return;

    for (uint16_t offset = start; offset < end; offset += 16){
        printd("%04X : ", offset);
        for (int j = 0; j < 16; j++){
            if ((offset + j) < end){
                printd("%02X ", song_buffer[offset + j]);
            } else {
                printd("   ");
            }
        }
        printd("\n");
    }
}

static void dump_buffer(){
    uint16_t idx[10];
    bool non_mod3 = false;  // Is the part length is not divisible by 3?

    if (actual_song_size <= 0){
        printd("song_buffer is empty\n");
        return;
    }

    uint16_t offset = 0;

    if (numpart < 1 || numpart > 9){
        return;
    }

    // Header
    printd("\nHeader\n\n");
    printd("%04X : %02X\n", offset, numpart); 
    offset++;

    // Index table
    printd("%04X : ", offset);
    for (int i = 0; i < numpart; i++){
        idx[i] = (song_buffer[i * 2 + 2] << 8) + song_buffer[i * 2 + 1];
        printd("%04X ", idx[i]); 
        offset += 2;
    }
    pline(1, 1);

    // Subroutines
    if (offset != idx[0]){
        uint16_t buflen = ((2 * numpart + 3) / 3) * 3;
        int sub = 0;

        while (idx[0] - offset >= buflen + 3){
            printd("\nSub %d\n\n", sub++);
            printd("%04X : ", offset);
            int r = buflen % 2;
            for (int i = 0; i < buflen; i++){
                printd("%02X ", song_buffer[offset + i]);
                if (r % 2) { printd(" "); }
                r++;
            }
            offset += buflen;
            printd("\n\n");

            // Subprogram
            uint8_t op = 0;
            while (offset < idx[0] && op != 0xFE && op != 0xCA){
                printd("%04X :", offset);
                for (int cmd = 0; cmd < COMMANDS_PER_LINE; cmd++){
                    if (offset >= idx[0]) break;
                    op = song_buffer[offset];
                    if (op != 0xFE) {
                        printd(" %02X", song_buffer[offset++]);
                        if (offset < idx[0]) printd(" %02X", song_buffer[offset++]);
                        if (offset < idx[0]) printd(" %02X", song_buffer[offset++]);
                        printd(" ");
                        if (op == 0xCA) {
                            pline(1, 0);  // end of command sequence
                            break;
                        } 
                    } else {
                        break;
                    }
                }
                printd("\n");
            }
        }

        // after the last sub, if there is a remainder
        if (offset < idx[0]) {
            printd("\nUnknown (subs -> part 0)\n\n");
            dump_gap(offset, idx[0]);
        }
    }
  
    // Part Data
    idx[numpart] = actual_song_size - 160 - 1; 

    bool terminated = true;
    for (int i = 0; i < numpart; i++){
        if (!terminated){
            if (non_mod3){
                printd("\nThe part length is not divisible by 3");
            } else { 
                printd("\nThe part is not terminated by STOP");
            }    
            pline(1, 1);
        }
        printd("\nPart %d\n\n", i);
        offset = idx[i];
        non_mod3 = false;
        terminated = false;

        while (offset < idx[i + 1] && !terminated){
            printd("%04X :", offset);
            
            for (int cmd = 0; cmd < COMMANDS_PER_LINE; cmd++){
                if (offset >= idx[i + 1]) break;

                bool is_break = (offset == parts[i].current_pos);

                if (is_break) {
                    printd("[");
                } else {
                    printd(" ");
                }

                uint8_t op = song_buffer[offset];
                for (int b = 0; b < 3; b++){
                    if (offset < idx[i + 1]){
                        printd("%02X", song_buffer[offset++]);
                        if (b < 2) printd(" ");
                    } else {
                        non_mod3 = true;
                    }
                }

                if (is_break) {
                    printd("]");
                } else {
                    printd(" ");
                }

                if (op == 0xCB || op == 0xFF){
                    if (non_mod3){
                        printd("\n\nThe part length is not divisible by 3");
                    }
                    pline(1, 0);  // end of command sequence
                    terminated = true;
                    break;
                }

            }
            printd("\n");
        }

        if ((i >= (numpart - 1)) && (!terminated)){
            printd("\nThe last part is not terminated by END");
            pline(1, 1); 
        }

        // The remaining bytes after the STOP/END up to the next part or the footer
        if (offset < idx[i + 1]) {
            printd("\nUnknown (part %d -> %s)\n\n",
                   i, (i + 1 < numpart) ? "next part" : "footer");
            dump_gap(offset, idx[i + 1]);
            pline(0, 1);
        }
    }

    // Suggested speed
    offset = idx[numpart];
    if (non_mod3){ // the last part is over the expected footer position
        printd("\nFooter is encroaching the last part\n\n");
    } else {
        printd("\nFooter\n\n");
    }
    printd("%04X : %02X\t\tSPEED\t%d\n", offset, song_buffer[offset], song_buffer[offset]);
    offset++;

    // Title text
    screen_only();
    dump_mon_range(offset,actual_song_size - 1, soft_80col);
    recover_debug_print();
    serial_only();
    dump_mon_range(offset,actual_song_size - 1, true);
    recover_debug_print();
}

// Table of note names for 24 notes
static const char *const NOTE_NAMES[24] = {
    "AN", "AN",
    "AS", "BF",
    "BN", "CF",
    "CN", "BS",
    "CS", "DF",
    "DN", "DN",
    "DS", "EF",
    "EN", "FF",
    "FN", "ES",
    "FS", "GF",
    "GN", "GN",
    "GS", "AF"
};

// Command string table
static const char* get_cmd_mnemonic(uint8_t op) {
    if (op <= 0xBF) return "NOTE";
    switch (op) {
        case 0xC0: return "REST";
        case 0xC1: return "GAP";
        case 0xC2: return "TRANSP";
        case 0xC3: return "ATTACK";
        case 0xC4: return "DECAY";
        case 0xC5: return "VOLUME";
        case 0xC6: return "SUSTAIN";
        case 0xC7: return "RELEASE";
        case 0xC8: return "CHANNEL";
        case 0xC9: return "CALL";
        case 0xCA: return "RETURN";
        case 0xCB: return "STOP";
        case 0xCC: return "TEMPO";
        case 0xCD: return "FUZZ";
        case 0xFB: return "QUATER";
        case 0xFC: return "KEY";
        case 0xFD: return "TIME";
        case 0xFE:
        case 0xFF: return "END";
        default:   return "UNKNOWN";
    }
}

static const char *const PAN_NAMES[4] = { "L", "M", "R", "?" };

static uint16_t command_length[9] = {3, 3, 3, 3, 3, 3, 3, 3, 3};    // Command length
static uint16_t last_duration[9];                                   // Last duration holder

// Helper to look up a number (0–99) from a subroutine address
static int find_sub_index(uint16_t target_addr, const uint16_t *sub_table, int sub_count) {
    for (int i = 0; i < sub_count; i++) {
        if (sub_table[i] == target_addr) {
            return i;
        }
    }
    return -1; // If not found
}

// Function that disassembles and outputs a single instruction
static void print_disasm_instruction(int8_t part, uint16_t addr, uint8_t op, uint8_t p1, uint8_t p2, const uint16_t *sub_table, uint8_t sub_count) {
    if (op <= 0xBF) {
        // NOTE
        int octave = op / 24;
        int index = op % 24;
        uint16_t duration = p1 | (p2 << 8);
        if (part >= 0 && part < 9){
            if (command_length[part] == 3) {
                last_duration[part] = duration;
                printd("%s%d\t%u\n", NOTE_NAMES[index], octave, duration);
            } else if (command_length[part] == 2){
                printd("%s%d\t(%u)+%u\n", NOTE_NAMES[index], octave, last_duration[part] & 0xFF00, duration & 0xFF);
            } else if (command_length[part] == 1){
                printd("%s%d\t(%u)\n", NOTE_NAMES[index], octave, last_duration[part]);
            }    
        } else { // within soubroutine
            printd("%s%d\t%u\n", NOTE_NAMES[index], octave, duration);
        }
    } 
    else if (op == 0xC0) {
        // REST
        uint16_t duration = p1 | (p2 << 8);
        if (part >= 0 && part < 9){
            if (command_length[part] == 3) {
                last_duration[part] = duration;
                printd("REST\t%u\n", duration);
            } else if (command_length[part] == 2){
                printd("REST\t(%u)+%u\n", last_duration[part] & 0xFF00, duration & 0xFF);
            } else if (command_length[part] == 1){
                printd("REST\t(%u)\n", last_duration[part]);
            }    
        } else { // within soubroutine
            printd("REST\t%u\n", duration);
        }
    } else if (op == 0xC8) {
        // CHANNEL
        int pan_idx = (p2 >> 2) & 0x03;
        int ch_idx = p2 & 0x03;
        printd("CHANNEL\t%s, %d\n", PAN_NAMES[pan_idx], ch_idx);
    } else if (op == 0xC9) {
        // CALL (subroutine number is retrieved from a table)
        uint16_t sub_param = p1 | (p2 << 8);
        int sub_num = find_sub_index(sub_param, sub_table, sub_count);
        if (sub_num >= 0) {
            printd("CALL\t%d\n", sub_num);
        } else {
            printd("CALL\t? (0x%04X)\n", sub_param);
        }
    }
    else if (op == 0xCA) {
        printd("RETURN\n");
    }
    else if (op == 0xCD) {
        // FUZZ
        if (p2 == 0){
            printd("FUZZ\tOFF\n");
        } else if (p2 == 0x60){
            printd("FUZZ\tON\n");
        } else {
            printd("FUZZ\t? (%d)\n", p2);
        }
    } 
    else if (op == 0xD0){
        // Sub-tick Interval
        printd("SUBTICK\t%u\t\t; TEC 0x%02X, 0x%02X, 0x%02X\n", p1 | (p2 << 8), op, p1, p2);
    }
    else if (op == 0xD1){
        // Command Length
        printd("CMDLEN\t%u\t\t; TEC 0x%02X, 0x%02X, 0x%02X\n", p1 | (p2 << 8), op, p1, p2);
    }
    else if (op >= 0xE0 && op <= 0xEF) {
        // Driver Extended commands
        printd("TEC\t$%02X, $%02X, $%02X\n", op, p1, p2);
    } 
    else if (op == 0xF0) {
        // NOTE OFF (Used in direct mode only)
        printd("NOTE\tOFF\t\t; Direct mode song buffer only\n");
    }
    else if (op == 0xF1) {
        // NOTE ON (Used in direct mode only)
        printd("NOTE\tON, %d\t\t; Direct mode song buffer only\n", p1);
    }
    else if (op == 0xF2) {
        // LOOP (Used in direct mode only)
        printd("LOOP\t$%04X\t\t; Direct mode song buffer only\n", addr - 6);
    }
    else if (op == 0xFC) {
        // KEY
        printd("KEY\t");
        if (p1 == 0x00) {
            printd("C\n");
        } else {
            int count = p1 & 0x07;
            char kind = (p1 & 0x80) ? 'S' : 'F';
            printd("%d%c\n", count, kind);
        }
    }
    else if (op == 0xFD) {
        // TIME
        printd("TIME\t%u/%u\n", p1, p2);
    }
    else {
        // General commands (GAP, VOLUME, TRANSPOSE, CHANNEL, etc.)
        uint16_t param = p1 | (p2 << 8);
        printd("%s\t%u\n", get_cmd_mnemonic(op), param);
    }
}

static void list_buffer(){
    uint16_t sub_table[100];
    uint16_t sub_count = 0;
    uint16_t idx[10];

    if (actual_song_size <= 0){
        printd("song_buffer is empty\n");
        return;
    }

    uint16_t offset = 0;

    if (numpart < 1 || numpart > 9){
        return;
    }

    for (int i = 0; i < 9; i++){
        command_length[i] = 3;  // default command length
    }

    // Header
    printd("\nHeader\n\n");
    printd("%04X : %02X\t\tDB\t%d\t\t; numpart\n", offset, numpart, numpart); 
    offset++;

    // Index table
    for (int i = 0; i < numpart; i++){
        printd("%04X : ", offset);
        idx[i] = (song_buffer[i * 2 + 2] << 8) + song_buffer[i * 2 + 1];
        printd("%02X %02X\t\tDW\t$%04X\t\t; Part %d\n", song_buffer[i * 2 + 1], song_buffer[i * 2 + 2], idx[i], i); 
        offset += 2;
    }
    pline(1, 1);

    // Subroutines
    if (offset != idx[0]){
        uint16_t buflen = ((2 * numpart + 3) / 3) * 3;

        while (idx[0] - offset >= buflen + 3){
            sub_table[sub_count] = offset + (buflen - (numpart * 2));
            printd("\nSub %d\n\n", sub_count++);
            printd("%04X : ", offset);
            int r = buflen % 2;
            for (int i = 0; i < buflen; i++){
                printd("%02X ", song_buffer[offset + i]);
                if (r % 2) { printd(" "); }
                r++;
            }
            offset += buflen;
            printd("\n\n");

            // Subprogram
            uint8_t op = 0;
            while (offset < idx[0] && op != 0xFE && op != 0xCA){
                op = song_buffer[offset];
                if (op != 0xFE){
                    printd("%04X : ", offset);
                    printd("%02X %02X %02X\t\t", song_buffer[offset], song_buffer[offset+1], song_buffer[offset+2]); 
                    print_disasm_instruction(-1, offset, song_buffer[offset], song_buffer[offset + 1], song_buffer[offset + 2], sub_table, sub_count); 
                    offset += 3;
                    if (op == 0xCA){
                        pline(1, 0);
                    }
                }
            }
            printd("\n");
        }
        // after the last sub, if there is a remainder
        if (offset < idx[0]) {
            printd("\n\nUnknown (subs -> part 0)\n\n");
            dump_gap(offset, idx[0]);
        }
    }
  
    // Part Data
    idx[numpart] = actual_song_size - 160 - 1; 

    for (int i = 0; i < numpart; i++){
        printd("\n\nPart %d\n\n", i);
        offset = idx[i];
        uint8_t op = 0;
        while (offset < idx[i + 1] && op != 0xFF && op != 0xCB){
            op = song_buffer[offset];
            uint16_t parm = (song_buffer[offset+2] >> 8) + song_buffer[offset+1];
            printd("%04X : ", offset);
            if (op <= 0xC0){    // if NOTE or REST, then target of the shortcut command
                if (command_length[i] == 1){
                    printd("%02X      \t\t", song_buffer[offset]); 
                    print_disasm_instruction(i, offset, song_buffer[offset], song_buffer[offset + 1], song_buffer[offset + 2], sub_table, sub_count); 
                } else if (command_length[i] == 2){
                    printd("%02X %02X   \t\t", song_buffer[offset], song_buffer[offset+1]); 
                    print_disasm_instruction(i, offset, song_buffer[offset], song_buffer[offset + 1], song_buffer[offset + 2], sub_table, sub_count); 
                    last_duration[i] = (last_duration[i] & 0xFF00) + song_buffer[offset+1];
                } else {
                    printd("%02X %02X %02X\t\t", song_buffer[offset], song_buffer[offset+1], song_buffer[offset+2]); 
                    print_disasm_instruction(i, offset, song_buffer[offset], song_buffer[offset + 1], song_buffer[offset + 2], sub_table, sub_count); 
                    last_duration[i] = parm;
                }
                offset += command_length[i];
            } else {    // 3 byte per 1 command
                if ((op == 0xD1) && (parm >= 1) && (parm <=3)){  // TEC 0xD1
                    command_length[i] = parm;   // Set new Command length       
                }
                if((idx[i + 1] - offset) >= 3){ 
                    printd("%02X %02X %02X\t\t", song_buffer[offset], song_buffer[offset+1], song_buffer[offset+2]); 
                    print_disasm_instruction(i, offset, song_buffer[offset], song_buffer[offset + 1], song_buffer[offset + 2], sub_table, sub_count); 
                } else if((idx[i + 1] - offset) == 2){
                    printd("%02X %02X\t\t", song_buffer[offset], song_buffer[offset+1]); 
                    print_disasm_instruction(i, offset, song_buffer[offset], song_buffer[offset + 1], song_buffer[offset + 2], sub_table, sub_count); 
                } else {
                    printd("%02X\t\t", song_buffer[offset]); 
                    print_disasm_instruction(i, offset, song_buffer[offset], song_buffer[offset + 1], song_buffer[offset + 2], sub_table, sub_count);                    
                }
                offset += 3;
            }
            if (op == 0xCB || op == 0xFF){
                pline(1, 0);  // end of command sequence
                break;
            }
            sleep_while_tusb(3);
        }

        // The remaining bytes after the STOP/END up to the next part or the footer
        if (offset < idx[i + 1]) {
            printd("\n\nUnknown (part %d -> %s)\n\n",
                   i, (i + 1 < numpart) ? "next part" : "footer");
            dump_gap(offset, idx[i + 1]);
            pline(1, 0);
        }
    }
    
    // Suggested speed
    if (offset > idx[numpart]){ // over the expected footer position
 	    offset = idx[numpart];
        printd("\n\nFooter is encroaching the last part\n\n");
    } else {
        offset = idx[numpart];
        printd("\n\nFooter\n\n");
    }
    printd("%04X : %02X\t\tSPEED\t%d\n", offset, song_buffer[offset], song_buffer[offset]);
    offset++;

    // Title text
    screen_only();
    dump_mon_range(offset,actual_song_size - 1, soft_80col);
    recover_debug_print();
    serial_only();
    dump_mon_range(offset,actual_song_size - 1, true);
    recover_debug_print();
}

static void abort_current(){
    printd("Wait...\n");
    abort_play();
    sleep_while_tusb(700);
}

static void show_break(){
    printd("\n");
    if (numpart > 0){
        printd("Break at "); 
        for (int i = 0; i < numpart; i++){
            printd("%d:%04X ", i, parts[i].current_pos);
        }
    printd("\n"); 
    }
}

// Trim leading and trailing whitespace
static void normalize_shallow_path(const char *src, char *dst, size_t dst_size) {
    if (dst_size == 0) return;
    dst[0] = '\0';
    if (src == NULL) return;

    while (*src == ' ' || *src == '\t') src++;

    size_t len = strlen(src);
    while (len > 0 && (src[len - 1] == ' ' || src[len - 1] == '\t')) {
        len--;
    }

    if (len + 1 > dst_size) {
        len = dst_size - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

// String to pass to FatFs when specifying the root (Directory)
static const char *to_fatfs_dir_path(const char *norm_path) {
    if (norm_path == NULL || norm_path[0] == '\0' || strcmp(norm_path, "/") == 0) {
        return ""; // In FatFs, the root directory can be specified as "" or "/"
    }
    return norm_path;
}

// String to pass to FatFs when specifying the root (File)
static const char *to_fatfs_file_path(const char *norm_path) {
    if (norm_path == NULL) return "";
    return (norm_path[0] == '/') ? (norm_path + 1) : norm_path;
}

static void do_catalog(const char *raw_arg) {
    char path[MAX_PATH_LEN];
    normalize_shallow_path(raw_arg, path, sizeof(path));

    // If no arguments are provided, list the routes
    const char *target_for_check = (path[0] == '\0') ? "/" : path;
    const char *ff_path = to_fatfs_dir_path(target_for_check);

    DIR dir;
    FILINFO fno;
    FRESULT res = f_opendir(&dir, ff_path);
    if (res != FR_OK) {
        error_beep();
        printd("CATALOG error (%d): %s\n", (int)res, target_for_check);
        return;
    }

    printd("DIRECTORY: %s\n", target_for_check);

    uint16_t file_count = 0;
    uint16_t dir_count = 0;

    for (;;) {
        res = f_readdir(&dir, &fno);
        if (res != FR_OK) {
            error_beep();
            printd("Read dir error (%d)\n", (int)res);
            break;
        }

        // Ends with a final entry (where the filename is empty)
        if (fno.fname[0] == '\0') {
            break;
        }

        // Exclude "." and ".."
        if (strcmp(fno.fname, ".") == 0 || strcmp(fno.fname, "..") == 0) {
            continue;
        }

        if (fno.fattrib & AM_DIR) {
            printd("<DIR>      %s\n", fno.fname);
            dir_count++;
        } else {
            printd("  %7lu  %s\n", (unsigned long)fno.fsize, fno.fname);
            file_count++;
        }
    }

    f_closedir(&dir);
    printd("%u file(s), %u dir(s)\n", (unsigned)file_count, (unsigned)dir_count);
}

static void do_load(const char *raw_arg) {
    char path[MAX_PATH_LEN];
    normalize_shallow_path(raw_arg, path, sizeof(path));

    const char *ff_path = to_fatfs_file_path(path);

    load_song_file(ff_path);
}

static void do_save(const char *raw_arg, uint16_t size) {
    char path[MAX_PATH_LEN];
    normalize_shallow_path(raw_arg, path, sizeof(path));

    if (size == 0) {
        printd("Nothing to save (size is 0)\n");
        return;
    }

    if (size > (size_t)SONG_BUFFER_SIZE) {
        printd("Invalid buffer size (%u)\n", (unsigned)size);
        return;
    }

    const char *ff_path = to_fatfs_file_path(path);

    save_song_file(ff_path, size);
}

#ifdef TONY_USE_CHMOD
static void do_set_readonly(const char *raw_arg, bool lock) {
    char path[MAX_PATH_LEN];
    FRESULT res;
    normalize_shallow_path(raw_arg, path, sizeof(path));

    const char *ff_path = to_fatfs_file_path(path);

    if (lock){
        res  = f_chmod(ff_path, AM_RDO, AM_RDO); // RO
    } else {
        res = f_chmod(ff_path, 0, AM_RDO);      // RW
    }    
    if (res != FR_OK) {
        error_beep();
        printd("LOCK/UNLOCK error (%d): %s\n", (int)res, path);
        return;
    }
    if (lock){
        printd("Set read only: %s\n", path);
    } else {
        printd("Set read/write: %s\n", path);
    }
}
#endif

// Determines whether the beginning matches "CMD" or "CMD <arg>", 
//  and returns a pointer to the start of the argument
static const char *match_keyword_arg(const char *cmd, const char *kw) {
    size_t kw_len = strlen(kw);
    if (strncmp(cmd, kw, kw_len) != 0) return NULL;
    if (cmd[kw_len] == '\0') return cmd + kw_len; // no argument
    if (cmd[kw_len] == ' ') {
        const char *arg = cmd + kw_len;
        while (*arg == ' ') arg++;
        return arg;
    }
    return NULL;
}

void parse_tony_ctrlcmd(const char *cmd, uint16_t len) {
    if (cmd == NULL || len == 0) {
        clear_cmd_buf();
        printd("\n]");  // prompt_char
        return;
    }

    // (1) Control Code
    if ((uint8_t)cmd[0] < 0x20) {
        if (cmd[0] == 0x05) {
            printf(WHO_AM_I);
        }
    }
    // (2) Command with path name: CATALOG / LOAD / SAVE
    else if (match_keyword_arg(cmd, "CATALOG") != NULL) {
        const char *path = match_keyword_arg(cmd, "CATALOG");
        do_catalog(path);
    }
    else if (match_keyword_arg(cmd, "LOAD") != NULL) {
        const char *path = match_keyword_arg(cmd, "LOAD");
        if (*path == '\0') {
            printd("Usage: LOAD <path>\n");
        } else {
            do_load(path);
        }
    }
    else if (match_keyword_arg(cmd, "SAVE") != NULL) {
        const char *path = match_keyword_arg(cmd, "SAVE");
        if (*path == '\0') {
            printd("Usage: SAVE <path>\n");
        } else {
            do_save(path, actual_song_size);
        }
    }
    #ifdef TONY_USE_CHMOD
    else if (match_keyword_arg(cmd, "LOCK") != NULL) {
        const char *path = match_keyword_arg(cmd, "LOCK");
        if (*path == '\0') {
            printd("Usage: LOCK <path>\n");
        } else {
            do_set_readonly(path, true);
        }
    }
    else if (match_keyword_arg(cmd, "UNLOCK") != NULL) {
        const char *path = match_keyword_arg(cmd, "UNLOCK");
        if (*path == '\0') {
            printd("Usage: UNLOCK <path>\n");
        } else {
            do_set_readonly(path, false);
        }
    }
    #endif
    // (3) Existing fixed commands
    else if (strcmp(cmd, "RUN AUTOPLAY") == 0) {
        abort_current();
        printd("Entering Autoplay mode\n");
        go_auto_play();
        if (g_play_mode == PLAY_ABORT){
            show_break();
        }
    }
    else if (strcmp(cmd, "RUN DIRECT") == 0) {
        abort_current();
        printd("Entering Direct mode\n");
        go_direct_mode();
        show_break();
    }
    else if ((strcmp(cmd, "MON") == 0) || (strcmp(cmd, "CALL-151") == 0)) {
        printd("Entering Monitor mode\n");
        go_monitor_mode();
    }
    else if (strcmp(cmd, "TEXT") == 0) {
        if (soft_switches != SOFTSW_TEXT_MODE) {
            soft_switches = SOFTSW_TEXT_MODE;
        } else {
            soft_80col = !soft_80col;
            clear_text_screen();
        }
    }
    else if (strcmp(cmd, "ECHO") == 0) {
        command_echo = true;
    }
    else if (strcmp(cmd, "NOECHO") == 0) {
        command_echo = false;
    }
    else if (strcmp(cmd, "DEBUG") == 0) {
        debug_print = DEBUG_PRINT_ALL;
    }
    else if (strcmp(cmd, "NODEBUG") == 0) {
        debug_print = DEBUG_PRINT_NONE;
    }
    else if (strcmp(cmd, "HELP") == 0) {
        printd(HELP_MSG);
    }
    else if (strcmp(cmd, "DUMP") == 0) {
        dump_buffer();
    }
    else if (strcmp(cmd, "LIST") == 0) {
        list_buffer();
    }
    else if (strcmp(cmd, "CHECK") == 0) {
        correct_song_data();
        error_printd();
    }
    else if (strcmp(cmd, "RECX") == 0) {
        rx_xmodem_to_song_buffer();
    }
    else if (strcmp(cmd, "RECB") == 0) {
        rx_raw_binary_to_song_buffer();
    }
    else if (strcmp(cmd, "PLAY") == 0) {
        if (numpart > 0 && actual_song_size > 167){
            serial_only();
            init_player();
            set_command_handler(parse_player_ctrlcmd);
            player();
            set_command_handler(parse_tony_ctrlcmd);
            recover_debug_print();
        } else {
            error_beep();
            printd("NO SONG LOADED\n");
        }
    }
    else if (strcmp(cmd, "ENVELOPE") == 0) {
        dump_envelope();
    }
    else {
        error_beep();
        printd("UNKNOWN COMMAND\n");
    }

    clear_cmd_buf();
    printd("\n]");   // prompt_char
}

void tony_init() {
    // Init Tony I/O
    init_led();                             // Initialize the UNCAL LED pin
    init_analog();                          // Initialize ADC for potentiometer and button reading
 
    // Init USB
    tusb_init();                            // initialize the TinyUSB stack
    serial_init();                          // serial, not using pico/stdio_usb to avoid conflicts with TinyUSB CDC
 
    // Apple2-VGA screen mode
    soft_80col = false;
    soft_monochrom = false;
    soft_scanline_emulation = false;
    soft_force_alt_textcolor = false;
    soft_switches = SOFTSW_TEXT_MODE;       // TEXT mode, PAGE 1

    // A little nostalgia
    sleep_ms(1300);                         // 555 timer for non initialized text 
    clear_text_screen();                    // Pico is equipped with an AUTOSTART ROM
    tony_show_msg(18, 0, "TONY");
    appleII_beep();                         // Beep!
    sleep_while_tusb(1200);                 // There is no pleasant seek noise
    tony_print("]");                        // prompt_char
    sleep_while_tusb(500);   

    // Let’s get to work
    set_song_stat_undefined();
    printd("\n\n========================================\n");
    printd("Tony started!\n");
}

void tony_loop() {
    g_button = read_button(); // BTN_EVENT_ENTER_PUSH might be returned
    g_button = read_button(); // BTN_EVENT_ENTER_HOLD is returned if the button is held down
    if (g_button == BTN_EVENT_ENTER_HOLD){
        printd("Entering Direct mode\n");
        disable_usb_msc();  // Disable MSC mode to prevent SD card access conflicts
        go_direct_mode();
        show_break();
    } else {
        printd("Entering Autoplay mode\n");
        hide_cursor();
        clear_mixed_screen(true);
        disable_usb_msc();  // Disable MSC mode to prevent SD card access conflicts
        go_auto_play();
        if (g_play_mode == PLAY_ABORT){
            show_break();
        }
    }
    debug_print = DEBUG_PRINT_ALL;
    set_command_handler(parse_tony_ctrlcmd);
    printd("\n]");  // prompt_char
    while(true){
        check_command_input();                  // Check USB Serial
        tud_task();
    }
}