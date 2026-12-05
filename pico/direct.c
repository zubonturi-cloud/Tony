/*
 *   direct.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <stdio.h>  // for serialdebug ports
#include <ctype.h>  // for isdigit
#include <string.h>
#include <stdlib.h>
#include "pico/stdlib.h"
#include "tusb.h"   // Tiny USB
#include "buffers.h"
#include "serial.h"
#include "display.h"
#include "engine.h"
#include "tony.h"
#include "tony_io.h"
#include "song_sanity.h"
#include "player.h"
#include "karaoke.h"
#include "file_handler.h"
#include "msc_callback.h"
#ifdef TONY_MODEL_SANTA_ANA
#include "PSG_driver.h"
#endif
#include "direct.h"

/*----------------------------------------------------------

    Direct execution mode

    Direct mode is a mode that allows you to send commands 
    directly to Tony via a USB serial connection—without 
    using an SD card—to trigger immediate actions.

    In this mode, you can play music that has already 
    been loaded into the song buffer or transferred from 
    an external source, playback and modify envelope 
    settings in real-time during performance. 
    Furthermore, even without sending external music data, 
    you can use commands to generate pseudo-note commands 
    within the song_buffer and trigger sound output using 
    external NOTE_ON and NOTE_OFF controls.

    Direct mode commands must be entered as one or more 
    command characters followed by a colon (:) and the 
    required parameters (separated by commas), and must be 
    terminated with a carriage return (<CR>). 
    Where a part number can be specified, an asterisk (*) 
    may be used to refer to all parts.

  ----------------------------------------------------------
    About the Envelope Modification Disable Bit

    The "Envelope Modification Disable Bit" is a flag
    that grants priority to external manipulations while 
    disabling any envelope changes triggered by the 
    execution of the song file itself.
    This bit is also accompanied by a set of bits that 
    indicate whether the settings for each envelope 
    parameter have been modified at least once since 
    playback began.

    If the envelope setting is modified externally via a 
    "direct mode" command, the MSB of the C8 command's 
    first parameter is set as the "Envelope Modification 
    Disable" bit.

    Furthermore, whenever envelope parameters are 
    modified—whether by a command executed by the engine 
    from within the buffer or by an external command—the
    corresponding bit in the first parameter of the C8 
    command is set to indicate that such a change has 
    occurred.
    This signifies that the values ​​within the `parts[]` 
    variable are no longer in their initial state, but 
    have instead been updated to values ​​with specific, 
    defined meanings.

    This feature is intended to assist with envelope 
    testing; the state of this disable bit is not saved 
    to the file.
    Reloading the file clears the effect of this bit.
-------------------------------------------------------------
*/

#define MAX_PARAMS 3

// Global
volatile bool direct_mode = false;          // direct engine access (internal generated music data) mode flag
volatile int8_t infinite_note[9];           // infinite duration NOTE_ON flag for direct access mode, 0=end of note or rest 

// Local
static char temp_buf[serial_cmd_buf_SIZE] = "";
static const uint16_t NUM_CMD_IN_BUF = 12;  // Number of functional commands in the song buffer
static const uint16_t NUM_DIR_CMD = 26;     // Number of commands defined in direct mode

static char print_buffer[MAX_PATH_LEN];     // debug print buffer

static uint16_t partpos[9];                 // Start position of each part in song data
static uint8_t cur_stereo[9];               // Current Channel setting
static uint16_t default_speed = 0;          // default speed, may be overwritten by temp command

static bool karaoke_running = false;

//    Command ID,       Command str,   arg,    min,    max,    Code,parmL,parmH (Default Envelope of ALF 13-3-1b)
#define CMD_TABLE \
    X(CMD_CHANNEL,      "CHANNEL",      2,      0,    255,   0xC8, 0x00, 0x00) \
    X(CMD_GAP,     	    "GAP",		    2,      0,  65535,   0xC1, 0xFF, 0xFF) \
    X(CMD_TRANSPOSE,    "TRANSPOSE",    2,      0,    255,   0xC2, 0x00, 0xFE) \
    X(CMD_ATTACK,  	    "ATTACK",	    2,      0,  65535,   0xC3, 0x00, 0x20) \
    X(CMD_DECAY,   	    "DECAY",	    2,      0,  65535,   0xC4, 0x32, 0x00) \
    X(CMD_VOLUME,  	    "VOLUME",	    2,      0,  65535,   0xC5, 0xD8, 0xD6) \
    X(CMD_SUSTAIN, 	    "SUSTAIN",	    2,      0,  65535,   0xC6, 0x00, 0x00) \
    X(CMD_RELEASE, 	    "RELEASE",	    2,      0,  65535,   0xC7, 0x32, 0x00) \
    X(CMD_FUZZ, 	    "FUZZ",	        2,      0,  65535,   0xCD, 0x00, 0x60) \
    X(CMD_NOTE_OFF,	    "OFF",          1,      0,      0,   0xF0, 0x00, 0x00) \
    X(CMD_NOTE_ON, 	    "NOTE",     	2,      0,   0xBF,   0xF1, 0x00, 0x00) \
    X(CMD_LOOP,         "LOOP",        -1,      0,      0,   0xF2, 0x00, 0x00) \
    X(CMD_TEC,          "EXT",          3,    224,    239,      0,    0,    0) \
    X(CMD_BINARY,       "BIN",          0,      0,      0,      0,    0,    0) \
    X(CMD_KARAOKE,      "KARAOKE",      0,      0,      0,      0,    0,    0) \
    X(CMD_PLAY,         "PLAY",         0,      0,      0,      0,    0,    0) \
    X(CMD_PAUSE,        "PAUSE",        0,      0,      0,      0,    0,    0) \
    X(CMD_INIT,         "INIT",         0,      0,      0,      0,    0,    0) \
    X(CMD_TEMPO,        "TEMPO",        2,      0,  65535,      0,    0,    0) \
    X(CMD_QUERY,        "QUERY",        1,      0,      0,      0,    0,    0) \
    X(CMD_XMODEM,       "XMODEM",       0,      0,      0,      0,    0,    0) \
    X(CMD_FILEPATH,     "FILEPATH",     0,      0,      0,      0,    0,    0) \
    X(CMD_CUE,          NULL,           0,      0,      0,      0,    0,    0) \
    X(CMD_ABORT, 	    NULL,     	    0,      0,      0,      0,    0,    0) \
    X(CMD_WHO, 	        NULL,     	    0,      0,      0,      0,    0,    0) \
    X(CMD_NEWLINE, 	    NULL,     	    0,      0,      0,      0,    0,    0)

    
typedef enum {
#define X(id, str, argc, min, max, code, pl, ph) id,
    CMD_TABLE
#undef X
} CommandId;

static const char * const command_name[] = {
#define X(id, str, argc, min, max, code, pl, ph) str,
    CMD_TABLE
#undef X
};

static const int8_t command_argc[] = {
#define X(id, str, argc, min, max, code, pl, ph) argc,
    CMD_TABLE
#undef X
};

static const uint16_t min_max[] = {
#define X(id, str, argc, min, max, code, pl, ph) min, max,
    CMD_TABLE
#undef X
};    

static const uint8_t direct_part[] = {
#define X(id, str, argc, min, max, code, pl, ph) code, pl, ph,
    CMD_TABLE
#undef X
};

// p_high for CHANNEL(STEREO) command
static const uint8_t direct_stereo[] = {
    0x00,               // Part0 pan=00 ch=00   L
    0x04,               // Part1 pan=01 ch=00   M
    0x08,               // Part2 pan=10 ch=00   R
    0x01,               // Part3 pan=00 ch=01   L
    0x05,               // Part4 pan=01 ch=01   M
    0x09,               // Part5 pan=10 ch=01   R
    0x02,               // Part6 pan=00 ch=10   L
    0x06,               // Part7 pan=01 ch=10   M
    0x0A                // Part8 pan=10 ch=10   R
};

static uint16_t partpos[9];             // Start position of each part
static uint16_t special_song_size;      // generated song size

// Serial command analysis results
typedef struct {        
    int cmd_index;                      // Index of the found command (-1: unknown/vague)
    int32_t parameter[MAX_PARAMS];      // Converted parameters (parameter[0]<0: all part)
    int success;                        // Success/failure flag (1: Success, 0: Error)
} ParseResult;

// parse direct command
static ParseResult parser(const char *input) {
    ParseResult result = {-1, {0, 0, 0}, 0};    // unknown, parameters are all 0, error 
    
    // Find the position of ':'
    const char *colon_pos = strchr(input, ':');
    if (!colon_pos){
        if (input == NULL) {    // Null input
            result.cmd_index = CMD_NEWLINE;
            result.success = 1;    // treated as a success
        } else if ((uint8_t)input[0] < 0x20) {
            if (input[0] == '?'){
                result.cmd_index = CMD_CUE;
                result.success = 1;    // treated as a success
            } else if (input[0] == '\x03'){
                result.cmd_index = CMD_ABORT;
                result.success = 1;    // treated as a success
            } else if (input[0] == '\x05'){
                result.cmd_index = CMD_WHO;
                result.success = 1;    // treated as a success
            } else if (input[0] == 0){ // empty line
                result.cmd_index = CMD_NEWLINE;
                result.success = 1;    // treated as a success
            }
        }
        return result;      // Error if ':' is missing
    }
    // Calculate command name length (check constraint: 2–10 characters)
    size_t cmd_len = colon_pos - input;
    if (cmd_len < 1 || cmd_len > 10) return result;

    // Match against command table (exact match & unique abbrev.)
    int match_index = -1;
    int match_count = 0;

    for (int i = 0; command_name[i] != NULL; i++) {
        // Mismatch if input is longer than the command in the table
        if (cmd_len > strlen(command_name[i])) continue;

        // Check for prefix match based on input length
        if (strncmp(input, command_name[i], cmd_len) == 0) {
            // exact match
            if (strlen(command_name[i]) == cmd_len) {
                match_index = i;
                match_count = 1;
                break;
            }
            // Count matches for abbrev.
            match_index = i;
            match_count++;
        }
    }
    
    // Return error if no match found or multiple hits
    if (match_count != 1) return result;
    result.cmd_index = match_index;

    if (command_argc[result.cmd_index] == 0){   // No args needed
        result.parameter[0] = -2;
        result.success = 1;
        return result;
    } else if (command_argc[result.cmd_index] < 0){ // Always error
        result.parameter[0] = -2;
        result.success = 0;
        return result;
    }

    // skip whitespace after ':' and read the first parameter
    const char *param_ptr = colon_pos + 1;
    while (*param_ptr == ' ') {
        param_ptr++;
    }

    // Formatting and validation (whitespace removal, character checks)
    int commas = 0;
    int stars = 0;
    char *temp_ptr = temp_buf;
    while (*param_ptr != '\0') {
        char c = *param_ptr++;

        if (c == ',') {
            commas++;
            *temp_ptr++ = c;
        } else if (c == '*' || c == '!') {
            stars++;
            *temp_ptr++ = c;
        } else if (isdigit((unsigned char)c)) {
            *temp_ptr++ = c;
        } else if (c == ' ') {
            // Remove spaces
        } else {
            return result;  // Invalid character
        }
    }
    *temp_ptr = '\0';

    // Check the number of commas and asterisks
    if (commas != command_argc[result.cmd_index] - 1) {
        return result; 
    }
    if (stars > 1) {
        return result;
    }

    // Convert to a numerical value
    temp_ptr = temp_buf;
    int parm_idx = 0;
    char *endptr;

    // check * is in right position
    if (stars > 0){
        if (*temp_ptr == '*'){
            result.parameter[0] = -1;
            parm_idx++;
            temp_ptr++;
        } else if (*temp_ptr == '!'){
            result.parameter[0] = -99;
            parm_idx++;
            temp_ptr++;
        } else {
            return result;
        }
    }
    while (*temp_ptr != '\0') {
        if (*temp_ptr == ',') {     // Skip commas
            temp_ptr++;
            continue;
        }

        long val = strtol(temp_ptr, &endptr, 10);

        // The pointer did not move (irregular input)
        if (temp_ptr == endptr) {
            return result;
        }

        // Range check
        if (val < 0 || val > 65535) {
            return result;
        }

        // Fail safe
        if (parm_idx >= MAX_PARAMS) {
            return result;
        }

        result.parameter[parm_idx++] = (unsigned short)val;

        // Advance the pointer (don't forget!)
        temp_ptr = endptr;
    }
    if (parm_idx == command_argc[result.cmd_index]){
        result.success = 1;
    }
    return result;
}

static void reset_CL(int8_t part){
    if (part < 0 || part > 8) { return; }
    parts[part].current_loudness = 0;                   // Reset the current volume
    parts[part].desired_loudness = 0;                   // The target volume of release is 0
    parts[part].keep_level = 0;                         // And once the release is complete, maintain it
}

static int set_direct_GAP(int8_t part, uint16_t parm){
    if (part >= numpart) { return 0; }
    if (part >= 0) {
        reset_CL(part);
        parts[part].gap = parm;
        song_buffer[partpos[part]+1] |= (C8_EM_DISABLE | C8_GAP_FLAG);
    } else if (part == -1) {
        for (int i = 0; i < numpart; i++){
            reset_CL(part);
            parts[i].gap = parm;
            song_buffer[partpos[i]+1] |= (C8_EM_DISABLE | C8_GAP_FLAG);
        }
    }    
    return 1;
}

static int set_direct_TRANSPOSE(int8_t part, uint8_t parml){
    if (part >= numpart || parml > min_max[CMD_TRANSPOSE * 2 + 1]) { return 0; }
    if (part >= 0) {
        reset_CL(part);
        parts[part].transpose = 0xFE00 | parml;
    } else if (part == -1)  {
        for (int i = 0; i < numpart; i++){
            reset_CL(part);
            parts[i].transpose = 0xFE00 | parml;
        }
    }    
    return 1;
}

static int set_direct_ATTACK(int8_t part, uint16_t parm){
    if (part >= numpart) { return 0; }
    if (part >= 0) {
        reset_CL(part);
        parts[part].attack_rate = parm;
        song_buffer[partpos[part]+1] |= (C8_EM_DISABLE | C8_ATTACK_FLAG);
    } else if (part == -1)  {
        for (int i = 0; i < numpart; i++){
            reset_CL(part);
            parts[i].attack_rate = parm;
            song_buffer[partpos[i]+1] |= (C8_EM_DISABLE | C8_ATTACK_FLAG);
        }
    }    
    return 1;
}

static int set_direct_DECAY(int8_t part, uint16_t parm){
    if (part >= numpart) { return 0; }
    if (part >= 0) {
        reset_CL(part);
        parts[part].decay_setting = parm;
        song_buffer[partpos[part]+1] |= (C8_EM_DISABLE | C8_DECAY_FLAG);
    } else if (part == -1)  {
        for (int i = 0; i < numpart; i++){
            reset_CL(part);
            parts[i].decay_setting = parm;
            song_buffer[partpos[i]+1] |= (C8_EM_DISABLE | C8_DECAY_FLAG);
        }
    }    
    return 1;
}

static int set_direct_VOLUME(int8_t part, uint16_t parm){
    if (part >= numpart) { return 0; }
    if (part >= 0) {
        reset_CL(part);
        parts[part].volume_setting = parm; 
        song_buffer[partpos[part]+1] |= (C8_EM_DISABLE | C8_VOLUME_FLAG);
    } else if (part == -1)  {
        for (int i = 0; i < numpart; i++){
            reset_CL(part);
            parts[i].volume_setting = parm;
            song_buffer[partpos[i]+1] |= (C8_EM_DISABLE | C8_VOLUME_FLAG);
        }
    }    
    return 1;
}

static int set_direct_SUSTAIN(int8_t part, uint16_t parm){
    if (part >= numpart) { return 0; }
    if (part >= 0) {
        reset_CL(part);
        parts[part].sustain_setting = parm;
        song_buffer[partpos[part]+1] |= (C8_EM_DISABLE | C8_SUSTAIN_FLAG); 
    } else if (part == -1)  {
        for (int i = 0; i < numpart; i++){
            reset_CL(part);
            parts[i].sustain_setting = parm;
            song_buffer[partpos[i]+1] |= (C8_EM_DISABLE | C8_SUSTAIN_FLAG);
        }
    }    
    return 1;
}

static int set_direct_RELEASE(int8_t part, uint16_t parm){
    if (part >= numpart) { return 0; }
    if (part >= 0) {
        reset_CL(part);
        parts[part].release_rate = parm;
        song_buffer[partpos[part]+1] |= (C8_EM_DISABLE | C8_RELEASE_FLAG);
    } else if (part == -1)  {
        for (int i = 0; i < numpart; i++){
            reset_CL(part);
            parts[i].release_rate = parm;
            song_buffer[partpos[i]+1] |= (C8_EM_DISABLE | C8_RELEASE_FLAG);
        }
    }    
    return 1;
}

static int set_direct_FUZZ(int8_t part, uint16_t parm){
    if (part >= numpart) { return 0; }
    if (part >= 0) {
        parts[part].noise_mask = parm;
    } else if (part == -1)  {
        for (int i = 0; i < numpart; i++){
            parts[i].noise_mask = parm;
        }
    }    
    return 1;
}

static int send_direct_TEC(int8_t part, uint8_t cmd, uint16_t parm){
    if (part >= numpart || cmd < min_max[CMD_TEC * 2] || cmd > min_max[CMD_TEC * 2 + 1]) { return 0; }
    if (part >= 0) {
        uint8_t pan = (cur_stereo[part] >> 2) & 0x03;
        uint8_t channel = cur_stereo[part] & 0x03;
        return tec_command(pan, channel, cmd, parm);
    } else {
        return 0;
    }
}

static void set_lowbyte(uint8_t part, uint8_t cmd, uint8_t parml){
    uint32_t cmd_offset = cmd * 3;

    song_buffer[partpos[part]+cmd_offset + 1] = parml;
}

static void set_highbyte(uint8_t part, uint8_t cmd, uint8_t parmh){
    uint32_t cmd_offset = cmd * 3;

    song_buffer[partpos[part]+cmd_offset + 2] = parmh;
}

static int do_direct_NOTE_OFF(int8_t part){
    if (part >= numpart) { return 0; }
    if (part >= 0) {
        if (infinite_note[part] == 1){          // if NOTE_ON has already occurred
            infinite_note[part] = 0;            // go next command
        }
    } else if (part == -1)  {
        for (int i = 0; i < numpart; i++){
            if (infinite_note[i] == 1){          // if NOTE_ON has already occurred
                infinite_note[i] = 0;            // go next command
            }
        }
    }    
    return 1;
}

static int do_direct_NOTE_ON(int8_t part, uint8_t parml){
    if (part >= numpart || parml > min_max[CMD_NOTE_ON * 2 + 1]) { return 0; }
    if (part >= 0) {
        set_lowbyte(part, CMD_NOTE_ON, parml);  // set pitch to the parm of NOTE_ON
        if (infinite_note[part] == -1){         // if RESTing now
            infinite_note[part] = 0;            // go next command
        }
    } else if (part == -1)  {
        for (int i = 0; i < numpart; i++){
            set_lowbyte(i, CMD_NOTE_ON, parml);  // set pitch to the parm of NOTE_ON
            if (infinite_note[i] == -1){         // if RESTing now
                infinite_note[i] = 0;            // go next command
            }
        }
    }    
    return 1;
}

static void dump_envelope(uint8_t part){
    if (part >= numpart) {
        printf("@%d(UNUSED)\n", part);
        return; 
    }
    printf("@%d(", part);
    if (song_buffer[partpos[part]+1] & C8_ATTACK_FLAG){
        printf("A=%u,", parts[part].attack_rate);
    } else {
        printf("A=NONE,");
    }
    if (song_buffer[partpos[part]+1] & C8_VOLUME_FLAG){
        printf("V=%u,", parts[part].volume_setting);
    } else {
        printf("V=NONE,");
    }
    if (song_buffer[partpos[part]+1] & C8_DECAY_FLAG){
        printf("D=%u,", parts[part].decay_setting);
    } else {
        printf("D=NONE,");
    }
    if (song_buffer[partpos[part]+1] & C8_SUSTAIN_FLAG){
        printf("S=%u,", parts[part].sustain_setting);
    } else {
        printf("S=NONE,");
    }
    if (song_buffer[partpos[part]+1] & C8_RELEASE_FLAG){
        printf("R=%u,", parts[part].release_rate);
    } else {
        printf("R=NONE,");
    }
    if (song_buffer[partpos[part]+1] & C8_GAP_FLAG){
        printf("G=%u", parts[part].gap);
    } else {
        printf("G=NONE");
    }
    printf(")\n"); 
}

static int do_answer_QUERY(int8_t part){
    if (part > 8) {
        return 0;
    } else if (part >= 0){
        dump_envelope(part);
    } else if (part == -1)  {
        for (int i = 0; i < 9; i++){
           dump_envelope(i);
        }
    }
    return 1;
}

// Generates special song data

static void clear_infinite_note(){
    // Initialize infinite duration flag for Non-direct mode 
    for (int i = 0; i < numpart; i++){
        infinite_note[i] = 0; 
    }
}

static void init_song_buffer(){

    song_buffer[0] = 9;
    // index table
    for (int part = 0; part < 9; part++) {

        uint16_t header_offset = 1 + (2 * 9);   // numpart + (index * 9);
        uint16_t part_offset = (NUM_CMD_IN_BUF * 3) * part;
        uint16_t part_pointer = header_offset + part_offset;
        uint8_t low_byte  = part_pointer & 0xFF;
        uint8_t high_byte = part_pointer >> 8;
        song_buffer[(part * 2) + 1] = low_byte;
        song_buffer[(part * 2) + 2] = high_byte;
        
        partpos[part] = part_pointer;
    }
    // part data
    for (int part = 0; part < 9; part++){
        for (int cmd = 0; cmd < NUM_CMD_IN_BUF; cmd++){
            uint16_t cmd_offset = cmd * 3;
            song_buffer[partpos[part]+cmd_offset] = direct_part[cmd_offset];
            song_buffer[partpos[part]+cmd_offset + 1] = direct_part[cmd_offset + 1];
            song_buffer[partpos[part]+cmd_offset + 2] = direct_part[cmd_offset + 2];
        }
        // Set a unique stereo channel selection byte for each part
        set_highbyte(part, 0, direct_stereo[part]);         // store in buffer as the first command's h parameter
        cur_stereo[part] = direct_stereo[part];             // for easy access to the current setting
    }
    // footer
    uint16_t footer_offset = 1+(9*2)+(NUM_CMD_IN_BUF*3*9);  // numpart + offset table + part data
    song_buffer[footer_offset] = 0xFF;                      // Suggested Speed
    for (int i = 0; i < 160; i++){
        song_buffer[footer_offset + i + 1] = 0xA0;
    }
    clear_infinite_note();
    special_song_size = footer_offset + 161;                // to check authenticity later
}

// sanity check of special song in song buffer
static bool special_song(){
    if (numpart != 9) { return false; }
    if (actual_song_size != special_song_size) { return false; }
    if (song_buffer[0x13 + (3 * 9)] != 0xF0)   { return false; }
    if (song_buffer[0x13 + (3 * 10)] != 0xF1)  { return false; }
    if (song_buffer[0x13 + (3 * 11)] != 0xF2)  { return false; }
    return true;    
}

static void get_stereo(){
   for (int i = 0; i < numpart; i++) {
        uint32_t header_offset = 1 + (i * 2);
        
        uint8_t low_byte  = song_buffer[header_offset];
        uint8_t high_byte = song_buffer[header_offset + 1];
        
        partpos[i] = (high_byte << 8) | low_byte;
        cur_stereo[i] = song_buffer[partpos[i] + 2];       // get Channel L,M,R data 
   }
}

void parse_direct_ctrlcmd(const char *buffer, uint16_t len){
    ParseResult res; 

    hide_cursor();
    res = parser(buffer); 
    if (res.success){
        if (res.cmd_index >= NUM_DIR_CMD){                  // bad command ID
            error_beep();
            printd("UNKNOWN COMMAND\n");
        } else {
            if (res.parameter[0] > 8){                      // bad part number
                error_beep();
                printd("BAD PART NUMBER\n");
            } else {
                int ok = 0; // 0 = parameter err, 1 = OK, 2 = negrect it
                switch(res.cmd_index){
                    case CMD_GAP:
                        ok = set_direct_GAP(res.parameter[0], res.parameter[1]);
                        break;

                    case CMD_TRANSPOSE:
                        ok = set_direct_TRANSPOSE(res.parameter[0], res.parameter[1]);
                        break;

                    case CMD_ATTACK:
                        ok = set_direct_ATTACK(res.parameter[0], res.parameter[1]);
                        break;

                    case CMD_DECAY:
                        ok = set_direct_DECAY(res.parameter[0], res.parameter[1]);
                        break;
                    
                    case CMD_VOLUME:
                        ok = set_direct_VOLUME(res.parameter[0], res.parameter[1]);
                        break;

                    case CMD_SUSTAIN:
                        ok = set_direct_SUSTAIN(res.parameter[0], res.parameter[1]);
                        break;

                    case CMD_RELEASE:
                        ok = set_direct_RELEASE(res.parameter[0], res.parameter[1]);
                        break;

                    case CMD_FUZZ:
                        ok = set_direct_FUZZ(res.parameter[0], res.parameter[1]);
                        break;

                    case CMD_NOTE_OFF:
                        if (!special_song()) { ok = -1; break; }
                        ok = do_direct_NOTE_OFF(res.parameter[0]);
                        break;

                    case CMD_NOTE_ON:
                        if (!special_song()) { ok = -1; break; }
                        ok = do_direct_NOTE_ON(res.parameter[0], res.parameter[1]);
                        break;

                    case CMD_TEC:
                        ok = send_direct_TEC(res.parameter[0], res.parameter[1], res.parameter[2]);
                        break;

                    case CMD_TEMPO:
                        if (res.parameter[1] == 0){     // reset to song's default speed
                            default_speed = parse_song_file();
                        } else {                        // change speed to 100..354
                            default_speed = res.parameter[1];
                        }
                        change_speed(calculate_paddle_tick(default_speed));
                        ok = 1;
                        break;

                    case CMD_BINARY:
                        stop_engine();
                        clear_infinite_note();
                        ok = rx_raw_binary_to_song_buffer();
                        correct_song_data();                                    // sanity check & fix
                        default_speed = parse_song_file();                      // read Suggeted Speed
                        get_stereo();
                        break;

                    // !!! It is the user's responsibility to ensure that the loaded 
                    // .alf file and the lyrics file are consistent with each other !!!
                    case CMD_KARAOKE:
                        stop_engine();
                        clear_infinite_note();
                        ok = rx_text_to_lyric_buffer(); 
                        get_stereo();
                        break;

                    case CMD_XMODEM:
                        stop_engine();
                        clear_infinite_note();
                        ok = rx_xmodem_to_song_buffer();
                        correct_song_data();                                    // sanity check & fix
                        default_speed = parse_song_file();                      // read Suggeted Speed
                        get_stereo();
                        break;

                     case CMD_INIT:                                             // prepare to use internal generated song data
                        stop_engine();
                        clear_infinite_note();
                        init_song_buffer();
                        set_song_stat_nonfile(9, special_song_size);
                        clear_mixed_screen(false);                              // Clear the screen
                        init_note_display(9);                                   // Initialize Apple II like screen for 9 parts
                        avertise_message("[DIRECT MODE]", 100, true);
                        start_engine(calculate_paddle_tick(255));               // Start engine with speed 255
                        ok = 1;
                        break;

                    case CMD_PLAY:
                        if (special_song()) { ok = -2; break; }
                        stop_engine();
                        clear_mixed_screen(false);                              // Clear the screen
                        init_note_display(numpart);                             // Initialize Apple II like screen for parts
                        show_title(song_title_idx);                             // Show title
                        tony_karaoke_init();
                        karaoke_running = true;
                        avertise_message("[DIRECT MODE]", 100, true);
                        if (default_speed == 0){
                            default_speed = parse_song_file();                  // get default speed
                        }
                        start_engine(calculate_paddle_tick(default_speed));
                        ok = 1;
                        break;

                    case CMD_PAUSE:
                        if (special_song()) { ok = -2; break; }
                        pause_alt_engine();
                        ok = 1;
                        break;

                    case CMD_QUERY:
                        ok = do_answer_QUERY(res.parameter[0]);
                        break;        

                    case CMD_FILEPATH:
                        if (current_song_path[0] != 0){
                            printf("%s\n", current_song_path);
                            tony_print(current_song_path);
                            tony_print("\n");
                        } else {
                            printf("No file loaded\n");
                            tony_print("No file loaded\n");
                        }    
                        ok = 1;
                        break;

                    case CMD_CUE:
                        printf("@%lu\n", current_song_tick);
                        snprintf(print_buffer, MAX_PATH_LEN, "%lu\n", current_song_tick);
                        tony_print(print_buffer);
                        ok = 1;
                        break;

                    case CMD_ABORT:
                        stop_engine(); 
                        if(!is_usb_msc_ejected()){
                            printd("Please eject USB drive from PC before exit\n");
                            if(is_usb_msc_in_use()){
                                printd("Wait... the drive is busy\n");
                                while(is_usb_msc_in_use()){
                                    sleep_while_tusb(200);
                                }
                                sleep_while_tusb(3000);
                            }
                        }
                        direct_mode = false;
                        printd("Abort Direct mode\n");
                        tony_print("ABORT DIRECT MODE\n");
                        ok = 1;
                        break;

                    case CMD_WHO:
                        printf(WHO_AM_I);
                        ok = 1;
                        break; 

                    case CMD_NEWLINE: // LF or CR only
                        ok = 2; // Do not answer
                        break;
                }
                if (ok == 1) {
                    printf("OK\n");
                } else if (ok == 0) {
                    error_beep();
                    printd("PARAMETER ERROR\n");
                } else if (ok == -1) {
                    error_beep();
                    printd("SONG BUFFER BROKEN\n");
                } else if (ok == -2) {
                    error_beep();
                    printd("NO FILE LOADED\n");
                } // else if (ok == 2) { negrect this input }
            }
        }
    } else {
        error_beep();
        printd("SYNTAX ERROR\n");
    }
    tony_echo('\n');
    tony_echo(prompt_char);
}

void direct_loop(){
    direct_mode = true;
    clear_mixed_screen(true);               // Clear the screen
    init_note_display(numpart);             // Initialize Apple II like screen
    tud_task();                             // TinyUSB task
    get_stereo();
    avertise_message("[DIRECT MODE]", 100, true);
    tony_echo('\n');
    tony_echo(prompt_char);
    while (direct_mode){
        tud_task();                         // TinyUSB task
        if (get_button_event() == BTN_EVENT_ENTER_HOLD){
            if (!is_usb_msc_in_use()){
                printd("Allowing MSC access to the SD card\n");
                enable_usb_msc();           // This causes the USB MSC to be enabled, allowing the host to access the SD card
            }
        }
        check_command_input();
        engine_running();   // to print debug info
        if (!tony_karaoke_update()){
            if (karaoke_running){
                show_title(song_title_idx); // Show title again
                karaoke_running = false;
            }
        }
    }
    clear_infinite_note();
    disable_usb_msc();  // This causes the USB MSC to be disabled, preventing the host from accessing the SD card
    printd("MSC access to the SD card disabled.\n");
    avertise_message("             ", 100, false);
}
