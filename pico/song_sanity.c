/*
 *   song_sanity.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "buffers.h"
#include "serial.h"
#include "song_sanity.h"

#define FF_NOT_FOUND (actual_song_size - 161)

typedef enum {
    FILE_INTEG_UNKNOWN = 0,     // not checked
    FILE_INTEG_PATCHABLE,       // file is clean upon loading
    FILE_INTEG_GOOD,            // good to play
    FILE_INTEG_NOT_FILE,        // data without file entity(Generated / Received data)
    FILE_INTEG_BAD_EOF,         // EOF is invalid
    FILE_INTEG_BAD_TITLE,       // invalid or short title
    FILE_INTEG_NO_END,          // no end command in last part
    FILE_INTEG_TOO_FAR,         // speed parameter mark (FF 00) not found
    FILE_INTEG_REMAIN1,         // part remainder = 1
    FILE_INTEG_REMAIN2,         // part remainder = 2
    FILE_INTEG_BROKEN
} Integrity;

// Global
Songstatus song_status = SONG_STAT_UNDEFINED;

// Static
static Integrity file_integrity = FILE_INTEG_GOOD;
static uint16_t end_low_parm;                   // Where to store the user-preferred speed value
static uint8_t file_origin;                     // saved file origin marker, 
static uint16_t last_part_start;
static uint16_t end_idx;
static uint16_t title_idx;                      // local working song_title_idx
static uint8_t saved_C8_parml[9];               // Saved C8 command parameters of each part

/*  
        Chenge Song_status functions
        -------------------------------------------------------

        All variables concerning the state of a song must be 
        modified exclusively through the set_song_stat_x() 
        series of functions provided here.

        -------------------------------------------------------
        About `lyric_buffer`

        Whether the `lyric_buffer` are valid is determined 
        by directly checking if `lyric_buffer[0]` is 0. 
        The contents of `lyric_buffer` are loaded either from a 
        file via `load_lyric_file()` (in `file_handler.c`) or 
        via a serial interface using `rx_text_to_lyric_buffer()` 
        (in `serial.c`); however, no checks are performed to 
        ensure consistency between the newly loaded `lyric_buffer` 
        and the `song_buffer` already in memory. Maintaining 
        this consistency is the user's responsibility.
        However, no checks are performed to ensure consistency 
        between the newly loaded `lyric_buffer` and the 
        `song_buffer` already present in memory; maintaining 
        this consistency is the user's responsibility. 
        The processes described here address only the 
        "invalidation" that occurs when previously established 
        consistency can no longer be maintained.
*/

//  Befor Loading
void set_song_stat_undefined(){
    song_status = SONG_STAT_UNDEFINED; 
    numpart = 0;
    actual_song_size = 0;
    song_title_idx = 0;
    file_integrity = FILE_INTEG_NOT_FILE;
    current_song_path[0] = 0;
    lyric_buffer[0] = 0;
}

//  File Loaded
void set_song_stat_fileload(const char *path, size_t size){
    song_status = SONG_STAT_FILELOAD;
    numpart = song_buffer[0];
    actual_song_size = size;
    song_title_idx = actual_song_size - 160;
    file_integrity = FILE_INTEG_UNKNOWN;
    memcpy(current_song_path, path, strlen(path) + 1);
    lyric_buffer[0] = 0;
}

// Edited by user
void set_song_stat_edited(size_t size){
    song_status = SONG_STAT_EDITED;                 // Edited by user
    numpart = song_buffer[0];
    actual_song_size = size;
    song_title_idx = actual_song_size - 160;
    file_integrity = FILE_INTEG_NOT_FILE;
    current_song_path[0] = 0;
    lyric_buffer[0] = 0;
}

void set_song_stat_swapped(size_t size){
    song_status = SONG_STAT_SWAPPED;                // Data Swapped by serial transfer
    numpart = song_buffer[0];
    actual_song_size = size;
    song_title_idx = actual_song_size - 160;
    file_integrity = FILE_INTEG_NOT_FILE;
    current_song_path[0] = 0;
    lyric_buffer[0] = 0;
}

void set_song_stat_nonfile(uint8_t parts, size_t size){
    song_status = SONG_STAT_NONFILE;                // Generated song without file
    numpart = parts;
    actual_song_size = size;
    song_title_idx = actual_song_size - 160;
    file_integrity = FILE_INTEG_NOT_FILE;           // not safe to patch user preferred speed               
    current_song_path[0] = 0;
    lyric_buffer[0] = 0;                            // lost connection between pre loaded lyrics
}

// Chenge Song_status - Local functions

static void set_song_stat_checked(){
    song_status = SONG_STAT_CHECKED;                // Checked
    // numpart unchanged
    // actual_song_size unchanged
    // song_title_idx unchanged
    // file_integrity unchanged
    // current_song_path unchanged
    // lyric_buffer unchanged
}

// Size changed
static void change_actual_size(size_t size){
    // song_status unchanged
    // numpart unchanged
    actual_song_size = size;                        // Size changed
    song_title_idx = actual_song_size - 160;
    // file_integrity unchanged
    // current_song_path unchanged
    // lyric_buffer unchanged
}

// ------------------------------------------------------------------------

/*
    song file inspection and repair

    This program checks the integrity of the song data in memory
    and records the results in file_integrity.
   
    If necessary, repair operations are performed only on the 
    data in memory; no file operations are executed.

    The position of the footer after repair is determined by 
    calculating a point 161 bytes prior to Actual_song_size.
    Any content located between the end of the part data and 
    the footer may be modified during the repair process.

    Since the original Apple II could only use uppercase letters, 
    song file titles are also restricted to uppercase letters.
    Files created for Tony may use lowercase letters in their titles. 
    Files intended for Tony can be distinguished by checking whether 
    the first parameter of the C8 command in Part 0 is the magic 
    number 0x94.

*/

// Returns a non-zero target address if patching is possible
uint16_t patch_target(){
    if (file_integrity == FILE_INTEG_PATCHABLE){    // if no format problem found on the first check
        return end_low_parm;                        //  then return patch target address(offset)
    } else {
        return 0;
    }        
}

// Print data status

void error_printd(){
    switch (file_integrity){
        case FILE_INTEG_UNKNOWN:
            printd("[Sanity] Song data is unchecked\n");
            break;      

        case FILE_INTEG_PATCHABLE:
            printd("[Sanity] FILE_INTEG_PATCHABLE\n");
            printd("[Sanity] Song data is clean\n");
            break;

        case FILE_INTEG_GOOD:
            printd("[Sanity] FILE_INTEG_GOOD\n");
            printd("[Sanity] Repaired (not patchable)\n");
            break;

        case FILE_INTEG_BROKEN:
            printd("[Sanity] FILE_INTEG_BROKEN\n");
            break;

        case FILE_INTEG_BAD_EOF:
            printd("[Sanity] FILE_INTEG_BAD_EOF\n");
            break;

        case FILE_INTEG_BAD_TITLE:
            printd("[Sanity] FILE_INTEG_BAD_TITLE\n");
            break;

        case FILE_INTEG_NO_END:
            printd("[Sanity] FILE_INTEG_NO_END\n");
            break;

        case FILE_INTEG_TOO_FAR:
            printd("[Sanity] FILE_INTEG_TOO_FAR\n");
            break;        

        case FILE_INTEG_REMAIN1:
            printd("[Sanity] FILE_INTEG_REMAIN1\n");
            break;  

        case FILE_INTEG_REMAIN2:
            printd("[Sanity] FILE_INTEG_REMAIN2\n");
            break;  

        default:
            break;
    }
}

// Is the title string in the correct position?
static void moving_scan() {
    uint16_t valid_count = 0;
    uint16_t scan_idx = actual_song_size - 1;
    uint16_t limit = last_part_start + 1;

    while (scan_idx >= limit) {
        uint8_t val = song_buffer[scan_idx];
        if (val >= 0x80 && val <= 0xDF) {   // Is that Apple II or Tony text?
            valid_count++;
            if (valid_count == 160) {       // Found a 160-character chunk
                if (scan_idx != title_idx){ // there was some gabage at the file tail
                    title_idx = scan_idx;
                    printd("[Sanity] EOF ERR: file truncated %d byte\n", actual_song_size - (title_idx + 160));
                    change_actual_size(title_idx + 160);    // truncate
                    file_integrity = FILE_INTEG_BAD_EOF; 
                } else {
                    end_low_parm = scan_idx - 3;            // right after the FF
                } 
                return;
            }
        } else {
            valid_count = 0;
        }
        if (scan_idx == 0) break;
        scan_idx--;
    }
    printd("[Sanity] TITLE ERR: Valid title not found\n");
    file_integrity = FILE_INTEG_BAD_TITLE;
    return;
}

// Is there an "END" in the final part?
static void search_ff_forward(){
    static uint8_t command_length = 3;
    end_idx = last_part_start;
    while (end_idx < title_idx) {
        int parm = (song_buffer[end_idx+2] << 8) | song_buffer[end_idx+1]; 
        if (song_buffer[end_idx] == 0xFF) { // END found
            return;
        } else if ((song_buffer[end_idx] == 0xD1) && (parm >= 1) && (parm <= 3)){ // TEC 0xD1?
            command_length = parm;
            end_idx += 3;
        } else if (song_buffer[end_idx] <= 0xC0){ // NOTE or REST?
            end_idx += command_length;
        } else {
            end_idx += 3;
        }
    } 
    file_integrity = FILE_INTEG_NO_END;
}

static bool insert_bytes(uint16_t insert_pos, uint8_t count, uint8_t val) {
    if (actual_song_size + count > SONG_BUFFER_SIZE) {
        return false;
    }

    // Shift the subsequent data by count bytes
    memmove(&song_buffer[insert_pos + count], 
            &song_buffer[insert_pos], 
            actual_song_size - insert_pos);

    // fill the space
    memset(&song_buffer[insert_pos], val, count);

    // update the size
    change_actual_size(actual_song_size + count);
    return true;
}

static void normalize_and_repair_footer() {
    if (title_idx < 4) return;

    uint8_t b0 = song_buffer[title_idx - 4];
    uint8_t b1 = song_buffer[title_idx - 3];
    uint8_t b2 = song_buffer[title_idx - 2];

    // Repair pattern 1: FF zz aa bb (Already normal)
    if (b0 == 0xFF) {
        // no need to repair
        return;
    }

    // Repair pattern 2: xx FF zz aa -> xx FF zz 00 aa
    if (b1 == 0xFF) {
        // Insert one 00 just before aa
        insert_bytes(title_idx - 1, 1, 0x00);
        title_idx++;
        printd("[Sanity] Repaired: Shifted title +1 byte (inserted 0x00)\n");
        return;
    }

    // Repair pattern 3: xx xx FF aa -> xx xx FF 00 00 aa
    if (b2 == 0xFF) {
        //Insert 00 00 just before aa
        insert_bytes(title_idx - 1, 2, 0x00);
        title_idx += 2;
        printd("[Sanity] Repaired: Shifted title +2 bytes (inserted 0x00 0x00)\n");
        return;
    }

    // Repair pattern 4: xx xx xx aa -> xx xx xx FF 00 00 aa
    if (insert_bytes(title_idx - 1, 3, 0x00)) { // Insert 3 bytes
        title_idx += 3;
        song_buffer[ title_idx - 4] = 0xFF;     // FF
        printd("[Sanity] Shifted title +3 bytes (inserted FF 00 00)\n");
    }
}

static void make_sure_ends(){
    int rem = (actual_song_size - last_part_start - 161) % 3;
    if (rem == 2){
        insert_bytes(title_idx - 4, 1, 0xFF);
        title_idx++;
        printd("[Sanity] one FF inserted at footer -3 to make modulo3 = 0\n");
    } else if (rem == 1){
        insert_bytes(title_idx - 4, 2, 0xFF);
        printd("[Sanity] two FFs inserted at footer -3 to make modulo3 = 0\n");
        title_idx += 2;
    }
}

/*
    Normalization of title text

    ALF files use codes in the 0x80–0xBF range 
    for titles, but some files may also contain 
    codes in the 0xC0–0xDF range.
    Since both ranges correspond to uppercase 
    English letters, they appear identical when 
    displayed.

    Here, the title area is scanned, and codes 
    are normalized to the 0x80–0xBF range.

    This applies only to files for the Apple II.

*/
static void normalize_title(void) {
    if (title_idx + 160 > SONG_BUFFER_SIZE) {
        return;
    }
    for (int i = 0; i < 160; i++) {
        uint8_t val = song_buffer[title_idx + i];
        if (val < 0x80) {
            song_buffer[title_idx + i] = 0xA0;  // replace with space char
        } else if (val >= 0xC0 && val <= 0xDF) {
            song_buffer[title_idx + i] -= 0x40;
        } else if (val >= 0xE0){
            song_buffer[title_idx + i] = 0xA0;  // replace with space char
        }
    }
}

void correct_song_data(){
    uint8_t low_byte;
    uint8_t high_byte;
    
    if (file_integrity == FILE_INTEG_UNKNOWN){      // only fresh file can be patchable
        file_integrity = FILE_INTEG_PATCHABLE;      // initialize the file status before evaluation
    } else if (file_integrity != FILE_INTEG_PATCHABLE){ // if already patchable then keep patchable
        file_integrity = FILE_INTEG_GOOD;           // else begin from not patchable
    }

    if (numpart < 1 || numpart > 9){                // no or too many parts
        file_integrity = FILE_INTEG_BROKEN;
        set_song_stat_checked();
        return; 
    }

    if (actual_song_size < 160){
        file_integrity = FILE_INTEG_BROKEN;         // too short file
        set_song_stat_checked();
        return;
    } 

    for (int16_t part = 0; part < numpart; part++){
        int16_t header_offset = 1 + (part * 2);
        low_byte  = song_buffer[header_offset];
        high_byte = song_buffer[header_offset + 1];
        int16_t part_start = (high_byte << 8) | low_byte;
        if (song_buffer[part_start] != 0xC8){
            file_integrity = FILE_INTEG_BROKEN;     // Every part must start with C8
            set_song_stat_checked();
            return;
        }
        saved_C8_parml[part] = song_buffer[part_start+1];   // Save original C8 Parameter L
        song_buffer[part_start+1] = 0;                      // and ensure it is 0 after sanity check
    }                                                       // (because Tony uses this as a runtime special flag bit)

    last_part_start = (high_byte << 8) | low_byte;  // This should be the anchor
    end_idx = last_part_start;                      // initial position of song command scan
    title_idx = actual_song_size - 160;             // initial song title position
    
    if (last_part_start >= title_idx){
        file_integrity = FILE_INTEG_BROKEN;         // can not play
        set_song_stat_checked();
        return;
    } 

    // Check the position of the title string
    moving_scan();

    // Check the position of END command of the last part
    search_ff_forward();

    // Origin
    switch (song_status){
        case SONG_STAT_FILELOAD:                    // freshly loaded song data
            file_origin = saved_C8_parml[0];        // then keep the marker
            break;
        case SONG_STAT_CHECKED:                     // already checked data
            // do nothing
            break;
        default:                                    // otherwise
            file_origin = 0xFF;                     // origin undefined
            break;
    }
    printd("[Sanity] File origin: ");
    if (file_origin == 0x94){
        printd("Tony (Marker %02X)\n", file_origin);
    } else if (file_origin < 0x80){
        printd("Apple (Marker %02X)\n", file_origin);
    } else {
        printd("Unknown\n");
    }   

    // Check last part lendth mod 3
    int remain = (actual_song_size - last_part_start - 161) % 3;
    if (remain == 1){ file_integrity = FILE_INTEG_REMAIN1; }
    if (remain == 2){ file_integrity = FILE_INTEG_REMAIN2; }
    printd("[Sanity] Last part length mod3 (0) = %d\n", remain);

    // Check the distance between END-TITLE
    int e_t_dist = (actual_song_size - 160) - end_idx;
    if (e_t_dist > 4 || e_t_dist < 2){ file_integrity = FILE_INTEG_TOO_FAR; }
    printd("[Sanity] END command to TITLE (4) = %d\n", e_t_dist);

    // Repair
    if (file_integrity != FILE_INTEG_PATCHABLE){ // something wrong?

        normalize_and_repair_footer();

        if (saved_C8_parml[0] != 0x94){ // Magic number 0x94 means this file was created for Tony
            // To ensure the END is executed, the length of the final part 
            // is adjusted to a multiple of 3
            make_sure_ends();
            // normalize title character code
            // since the Tony format allows the use of lowercase letters
            // (character codes 0xC0–0xDF) in titles, skip this correction
            normalize_title();
        }
    } else { // or if there is no issue, do not repair
        printd("[Sanity] No corrupted data was found\n");
    }
}
