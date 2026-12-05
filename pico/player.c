/*
 *   player.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <stdio.h>              // for serialdebug ports
#include <string.h>             // for memset
#include "pico/stdlib.h"
#include "tusb.h"               // Tiny USB
#include "buffers.h"
#include "tony.h"
#include "serial.h"
#include "player.h"
#include "engine.h"
#include "display.h"
#include "picker.h"
#include "file_handler.h"
#include "song_sanity.h"
#include "tony_io.h"
#include "karaoke.h"

/*
    This program uses a sound engine to play ALF-format music 
    data stored in memory, while monitoring and processing 
    inputs from buttons and potentiometer during playback.
*/

// The position where footer begins
#define FOOTER_OFFSET           161

// Indicator ID
#define STATUS_IND_REP_TRK      0
#define STATUS_IND_REP_ALL      1
#define STATUS_IND_SOLO         2
#define STATUS_IND_MUTE         3
#define STATUS_IND_CLEAR        4
#define STATUS_IND_PREV         5
#define STATUS_IND_PAUSE        6
#define STATUS_IND_NEXT         7
#define STATUS_IND_SPEED        8

// Indicators
static const char * const INDICATOR_TABLE[] = {
    "[REPEAT TRK]",         // 0
    "[REPEAT ALL]",         // 1
    "[SOLO SEL]  ",         // 2
    "[MUTE SEL]  ",         // 3
    "MUTE CLEARED",         // 4
    "[PREV]",               // 5
    "[PAUSE]",              // 6
    "[NEXT]",               // 7
    "SPEED:   "             // 8
};

// Status message ID
#define STATUS_MSG_ENT2CLR      0
#define STATUS_MSG_PN2SOLO      1
#define STATUS_MSG_PN2SEL       2
#define STATUS_MSG_PAUSE2ALT    3
#define STATUS_MSG_ENT2DEL      4
#define STATUS_MSG_ENT2SAVE     5
#define STATUS_MSG_UNPATCHABLE  6
#define STATUS_MSG_NOSUGGEST    7
#define STATUS_MSG_PREFERRED    8

// Status messages
static const char * const STATUS19_TABLE[] = {
    "PRESS AND HOLD [ENTER] TO UNMUTE ALL    ", // 0
    "USE [PREV]/[NEXT] TO SELECT SOLO PART   ", // 1
    "[PREV]/[NEXT] TO SELECT PART TO TOGGLE  ", // 2
    "USE [PAUSE] TO TOGGLE MUTE/UNMUTE PART: ", // 3
    "DELETE YOUR SPEED SETTING?   [ENTER]=YES", // 4
    "[ENTER] TO SAVE      SUGGESTED SPEED=   ", // 5
    "                     SUGGESTED SPEED=   ", // 6
    "                      NO SUGGESTED SPEED", // 7
    "                     PREFERRED SPEED=   "  // 8
};

// Global
volatile uint16_t user_preferred_speed;         // User-set speed (16-bit paddle value set by potentiometer)

// Local
static bool the_first_song = true;              // To detect the first song after power on is playing

static uint16_t suggested_speed;                // 8-bit paddle value embedded in the file footer
static uint16_t current_paddle_value = 200;     // Currently valid speed value expressed in units of the paddle timer

static char status18[41];                       // Display buffer for line 18
static char status19[41];                       // Display buffer for line 19

static uint16_t pot_volt = 0;                   // latest speed control potentiometer voltage (0..301)
static SpeedMode speed_mode = SPEED_MODE_CAL;   // The speed is read from file or being manually adjusted by the user

static bool paused = false;                     // PAUSE button status
static uint32_t doublepush = 0;                 // double push function switching timer
static uint32_t prevpushed = 0;                 // PREV button long push timer
static uint32_t pausepushed = 0;                // PAUSE button long push detect timer
static uint32_t nextpushed = 0;                 // NEXT button long push detect timer
static uint32_t entpushed = 0;                  // ENTER button long push detect timer

static MuteMode mute_mode = MUTE_MODE_NONE;     // User mute mode selector
static int8_t part_select = -1;                 // part selected by user
static bool some_muted = false;                 // True if there are any muted channels

// ---------- Status Display ----------

static void set_status18(uint8_t pos, const char *src){
    memcpy(&status18[pos], src, strlen(src));
}

static void set_status19(uint8_t pos, const char *src){
    memcpy(&status19[pos], src, strlen(src));
}

static void clear_status18(uint8_t pos, uint8_t len){
    memset(&status18[pos], ' ', len);
}

static void clear_status19(uint8_t pos, uint8_t len){
    memset(&status19[pos], ' ', len);
}

// show or hide indicator
static void indicator(int8_t indnum, bool lit){
    if (indnum <= STATUS_IND_CLEAR){            // from column 0, 12 characters
        if (lit) {
            memcpy(&status18[0], INDICATOR_TABLE[indnum], 12);
        } else {
            memset(&status18[0], ' ', 12);
        }
    } else if (indnum == STATUS_IND_PREV){      // from column 12, 6 characters
        if (lit) {
            memcpy(&status18[12], INDICATOR_TABLE[indnum], 6);
        } else {
            memset(&status18[12], ' ', 6);
        }
    } else if (indnum == STATUS_IND_PAUSE){     // from column 18, 7 characters
        if (lit) {
            memcpy(&status18[18], INDICATOR_TABLE[indnum], 7);
        } else {
            memset(&status18[18], ' ', 7);
        }
    } else if (indnum == STATUS_IND_NEXT){      // from column 25, 6 characters
        if (lit) {
            memcpy(&status18[25], INDICATOR_TABLE[indnum], 6);
        } else {
            memset(&status18[25], ' ', 6);
        }
    } else if (indnum == STATUS_IND_SPEED){     // from column 31, 9 characters
        if (lit) {
            memcpy(&status18[31], INDICATOR_TABLE[indnum], 9);
        } else {
            memset(&status18[31], ' ', 9);
        }
    }
}

// help message
static void help_msg(int8_t msgnum){
    if (msgnum >= 0){                            
        strncpy(status19, STATUS19_TABLE[msgnum], 40);
        status19[40] = '\0';
    } else {
        memset(&status19[0], ' ', 40);
    }
}

// Update status19 help message
static void update_status19(){
    char buffer[6];
 
    clear_status19(0, 40);                  // Default
    if(some_muted){
        help_msg(STATUS_MSG_ENT2CLR);
    }
    if(mute_mode == MUTE_MODE_SOLO){
        help_msg(STATUS_MSG_PN2SOLO);
    }
    if((mute_mode == MUTE_MODE_SEL) && (part_select < 0)){
        help_msg(STATUS_MSG_PN2SEL);
    }
    if((mute_mode == MUTE_MODE_SEL && part_select >= 0)){
        help_msg(STATUS_MSG_PAUSE2ALT);
        snprintf(buffer, sizeof(buffer), "%d", part_select);
        set_status19(39, buffer);
    }
    if(speed_mode == SPEED_MODE_DEL){
        if (patch_target()){    // if there is a target, then patchable 
            help_msg(STATUS_MSG_ENT2DEL);
        } else {
            help_msg(STATUS_MSG_PREFERRED);
            snprintf(buffer, sizeof(buffer), "%d", user_preferred_speed);
            set_status19(37, buffer);
        }
    }
    if(speed_mode == SPEED_MODE_UNCAL){
        if (patch_target()){    // if there is a target, then patchable
            help_msg(STATUS_MSG_ENT2SAVE);
        } else {
            help_msg(STATUS_MSG_UNPATCHABLE);
        }    
        if (suggested_speed != 0){
            snprintf(buffer, sizeof(buffer), "%d", suggested_speed);
            set_status19(37, buffer);
        } else {
            help_msg(STATUS_MSG_NOSUGGEST);
        }
    }
}

// show selected part marker on lores screen
static void show_part_selection(){
    for (int i = 0; i < numpart; i++){
        if(i == part_select){
            put_lores_block(0, i*2+1, LORES_WHITE);
        } else {
            put_lores_block(0, i*2+1, LORES_BLUE);
        }
    }
}

// ---------- Speed Selection ----------

//    If `user_preferred_speed` is set, the player will always prioritize 
//    that speed. When this setting is present, any TEMPO command embedded
//    in the song file is ignored. `user_preferred_speed` can be adjusted 
//    during playback by operating the potentiometer, and if there are no 
//    issues with the file format, can also be saved to the file via button
//    controls.
//
//    If `user_preferred_speed` is not set (or has been deleted), the player
//    attempts to use the `suggested_speed` found in the song file. Even if 
//    the suggested_speed is not located in the expected position, the player 
//    will use the value that appears to be the intended speed whenever possible.
//
//    If none of these settings are available, the player assumes a paddle speed
//    setting of "256" and uses that value.
//
//    Within the player.c, these speed values ​​are expressed in units of the Apple
//    II game paddle timer constant (10.7 µs).

// Selects a pre-specified speed according to the priority
//
// Priority     
//  High    User Preferred Speed set by the pot (If there are any)
//          TEMPO Command (If embedded in the song file)
//  Low     Suggested Speed (AppleII Paddle Value, exists in many cases)
//
static void set_default_speed(){
    if (user_preferred_speed != 0){
        current_paddle_value = user_preferred_speed;
        printd("   user_preferred speed: %d selected\n", user_preferred_speed);
    } else {
        current_paddle_value = suggested_speed;
        printd("   suggested speed: %d selected\n", suggested_speed);
    }
}

// Determine the correct `suggested_speed` and `user_preferred_speed` 
//
//  According to the manual, the speed value is represented by a 
//  single byte immediately preceding the footer text; however, it may 
//  actually be stored in a different location in some cases.
//  The data processed here has already been processed in song_sanity.c
//  and may differ from the data on the file.
//
static void get_speed_value(){
    uint16_t a_speed = song_buffer[actual_song_size - FOOTER_OFFSET];
    uint16_t b_speed = song_buffer[actual_song_size - FOOTER_OFFSET - 1];
    uint16_t z_speed = song_buffer[actual_song_size - FOOTER_OFFSET - 2];

    // For the majority of files, a_speed represents the Suggested Speed,
    // b_speed is also Suggested Speed ​​found in some demo files, and 
    // z_speed is Tony's user preferred speed.
    //
    // The user preferred speed ​​is within the range of 100 to 350 and 
    // stored as the setting value minus 99.
    // Values ​​outside this range are ignored and treated as 0.

    if (z_speed < 1 || z_speed > 251) {
        z_speed = 0;
    } else {
        z_speed += 99;
    }
    user_preferred_speed = z_speed;

    suggested_speed = a_speed;
    if (a_speed == 0){
        if (b_speed == 0){
            suggested_speed = 256;      // No speed is specified either a or b
        } else {
            suggested_speed = b_speed;
        }
    }
}

// ---------- Parse ----------

// Parse the file header and footer to get the number of parts and speed settings
uint16_t parse_song_file() {
    if (actual_song_size < 167) {
        printd("   Error: File too small\n");
        return 0;
    }
    
    if (numpart < 1 || numpart > 9) {
        printd("   Error: Invalid part count (%d)\n", numpart);
        return 0;
    }

    printd("   Song loaded: %d parts detected.\n", numpart);

    if (patch_target()){        // if there is a target, then patchable
        printd("   File is Patchable\n"); 
    }
    get_speed_value();          // Examine buffer and determine speed values
    set_default_speed();        // Select one speed value

    // debug print song_title  
    for (int line = 0; line < 4; line++) {
        printd("   Title %d: [", line + 1);
        for (int i = 0; i<40; i++){
            uint8_t c = song_buffer[song_title_idx + 40 * line + i];
            // Converting ALF to ASCII
            if (c<0x20){            // 0x00..0x1F       (Inverse Letters)
                c += 0x40;          //  to 0x40..0x5F
            } else if (c<0x40){     // 0x20..0x3F       (Inverse Symbols and numbers)
                c = c;              //  as is 0x20..3F
            } else if (c<0x60){     // 0x40..0x5F       (Flashing Letters)
                c = c;              //  as is 0x40..5F
            } else if (c<0x80){     // 0x60..0x7F       (Flashing Symbols and numbers)
                c -= 0x40;          //  to 0x20..0x3F
            } else if (c<0xA0){     // 0x80..0x9F       (Normal Letters (Control) [Standard in ALF])
                c -= 0x40;          //  to 0x40..0x5F
            } else if (c<0xC0){     // 0xA0..0xBF       (Normal Symbols and numbers [Standard in ALF])
                c -= 0x80;          //  to 0x20..0x3F
            } else if (c<0xE0){     // 0xC0..0xDF       (Normal Letters)
                c -= 0x80;          //  to 0x20..0x5F
            } else {        // E0..FF  0xE0..0xFf       (Normal Symbold and numbers (Alt))
                c -= 0xC0;          //  to 0x20..0x3F  
            }
            printd("%c", c);
        }
        printd("]\n");
    }
    return current_paddle_value;
}

// ---------- Mute control ----------

// User selected part mute / unmute
static void usermute_all(bool mute){
    if (mute){
        for (int part = 0; part < 9 ; part++){
            (void)part_mute(part, MUTE_OPTION_ON);
        }
    } else {
        for (int part = 0; part < 9 ; part++){
            (void)part_mute(part, MUTE_OPTION_OFF);
        }
    }
    some_muted = mute; 
}

static void select_solo_part(uint8_t solo){
    for (int part = 0; part < 9; part++){
        if(part == solo){
            (void)part_mute(part, MUTE_OPTION_OFF);
        } else {
            (void)part_mute(part, MUTE_OPTION_ON);
        }
    }
    some_muted = true;
}    

// ---------- Control panel and pot ----------

// Abort player
void abort_play(){
    g_play_mode = PLAY_ABORT;
    stop_engine();
    sleep_ms(150); 
}

// Abort current song
void abort_song(){
    g_play_mode = PLAY_NEXT;
    stop_engine();
    sleep_ms(150);
}

// Abort and takeback
void takeback_song(){
    g_play_mode = PLAY_PREV;                                    //   Go to the previous song
    stop_engine();
    sleep_ms(150);
}
 
// Initialize the operation panel
static void init_panel(){
    init_led();                             // Initialize the UNCAL LED pin
    init_analog();                          // adc initialize
}

// Speed ​​control pot
static void panel_pot(){
    static uint16_t last_volt = 0;
 
    pot_volt = read_pot() / 136;                                            // 0..40950 -> 0..301

    if (pot_volt < 37) {                                                    // When almost minimum now
        if(last_volt >= 37){                                                // UNCAL -> DEFAULT status change
            gpio_put(UNCAL_LED_PIN, false);                                  // turn off UNCAL led
            set_default_speed();                                            // set to default(CAL) speed
            if (get_current_tempo() == 0){                                  // no TEMPO command used
                change_speed(calculate_paddle_tick(current_paddle_value));
                printd("   CAL mode: PDL%d\n", current_paddle_value);
            } else {
                change_speed(get_current_tempo());                          // use tempo setting insted of paddle
                printd("   CAL mode: TEMPO setting restored\n");
            }    
            speed_mode = SPEED_MODE_CAL;                                    // now in default CAL mode            
            indicator(STATUS_IND_SPEED, false);                             // erase SPEED:nnn
        }
    } else {                                                                // A certain value
        if (the_first_song){                                                // Just update last_volt after power on, so that not to enter
            the_first_song = false;                                         //  UNCAL mode even if the pot is not in minimum on startup
        } else {
            if(last_volt < 37){
                gpio_put(UNCAL_LED_PIN, true);                              // DEFAULT -> UNCAL status change
                speed_mode = SPEED_MODE_UNCAL;
                indicator(STATUS_IND_SPEED, true);                          // now in variable UNCAL mode
            }
        } 
    } 
    last_volt = pot_volt;
}

// UNCAL mode
static void do_uncal(){
    char buffer[6];
    current_paddle_value = pot_volt + 19; 

    // deleting user preferred speed, standing by...
    if ((user_preferred_speed != 0) && (current_paddle_value < 100)) {
        current_paddle_value = 0;
        speed_mode = SPEED_MODE_DEL;
        snprintf(buffer, sizeof(buffer), "%d", user_preferred_speed);
        set_status18(37, buffer);

    // saving user preferred speed, standing by...  
    } else {  
        if (current_paddle_value < 100) { current_paddle_value = 100; }
        change_speed(calculate_paddle_tick(current_paddle_value)); 
        speed_mode = SPEED_MODE_UNCAL; 
        snprintf(buffer, sizeof(buffer), "%d", current_paddle_value);
        set_status18(37, buffer);
    }
}

// Execute button function

static void do_no_button(){
    indicator(STATUS_IND_NEXT, false);
    indicator(STATUS_IND_PREV, false);
    if ((mute_mode == MUTE_MODE_NONE) && (g_play_mode == PLAY_FINISHED)){
        indicator(STATUS_IND_CLEAR, false);     
    }
}

static void do_next_button(){
    if (mute_mode == MUTE_MODE_NONE) {
        g_play_mode = PLAY_NEXT;                                        // set play mode
        stop_engine();
        indicator(STATUS_IND_NEXT, true);
        paused = false;
        indicator(STATUS_IND_PAUSE, paused);
    } else if (mute_mode == MUTE_MODE_SOLO) {
        part_select = (part_select >= (numpart - 1)) ? 0 : part_select + 1;
        select_solo_part(part_select);
    } else if (mute_mode == MUTE_MODE_SEL){
        part_select = (part_select >= (numpart - 1)) ? 0 : part_select + 1;
        status19[39] = part_select + 0x30;
        show_part_selection();
    }
}

static void do_pause_button(){
    if (mute_mode == MUTE_MODE_NONE) {
        paused = !paused;                                               // alternate pause flag
        pause_engine(paused, true);                                     // control engine's pause/unpause
        indicator(STATUS_IND_PAUSE, paused);
    } else if (mute_mode == MUTE_MODE_SEL){
        some_muted = part_mute(part_select, MUTE_OPTION_ALT);           // Toggle part mute status
    }
}

static void do_prev_button(){
    if (mute_mode == MUTE_MODE_NONE) {
        uint32_t now_ms = to_ms_since_boot(get_absolute_time());
        if ((now_ms - doublepush) > 1500){                              // single push
            g_play_mode = PLAY_SAME;                                    //   Rewind to the begining of this song
        } else {                                                        // double push
            g_play_mode = PLAY_PREV;                                    //   Go to the previous song
        }    
        doublepush = now_ms;
        stop_engine();
        indicator(STATUS_IND_PREV, true);
        paused = false;
        indicator(STATUS_IND_PAUSE, paused);
    } else if (mute_mode == MUTE_MODE_SOLO) {
        part_select = (part_select <= 0) ? numpart - 1 : part_select - 1;
        select_solo_part(part_select);
    } else if (mute_mode == MUTE_MODE_SEL){
        part_select = (part_select <= 0) ? numpart - 1 : part_select - 1;
        status19[39] = part_select + 0x30;
        show_part_selection();
    }
}

static void do_enter_button(){
    if (patch_target() && (speed_mode != SPEED_MODE_CAL)){              // patchable and Speed <save> or <delete>?
        if (speed_mode == SPEED_MODE_UNCAL){
            pause_engine(true, true);                                   // pause before patch
            if(patch_song_file(current_song_path, patch_target(), (uint8_t)current_paddle_value - 99)){
                printd("   New preferred speed saved\n");
                indicator(STATUS_IND_SPEED, false);  
                speed_mode = SPEED_MODE_CAL;
                gpio_put(UNCAL_LED_PIN, false);                         // exit UNCAL status
            }
            g_play_mode = PLAY_SAME;
            stop_engine();
        } else if (speed_mode == SPEED_MODE_DEL){
            pause_engine(true, true);

            if(patch_song_file(current_song_path, patch_target(), 0)){
                printd("   User preferred speed deleted\n");
                indicator(STATUS_IND_SPEED, false);
                speed_mode = SPEED_MODE_CAL;
                gpio_put(UNCAL_LED_PIN, false);                         // exit UNCAL status
            }
            g_play_mode = PLAY_SAME;
            stop_engine();
        }
    } else {    // Repeat or Mute mode selection 
        if (g_play_mode == PLAY_REPEAT_TRACK){
            g_play_mode = PLAY_REPEAT_ALL;                              // repeat all playlist
            indicator(STATUS_IND_REP_ALL, true);
        } else if (g_play_mode == PLAY_REPEAT_ALL){
            g_play_mode = PLAY_FINISHED;                                // default playmode
            mute_mode = MUTE_MODE_SOLO;
            indicator(STATUS_IND_SOLO, true);
            part_select = -1;
        } else {    // g_play_mode is not repeat
            if (mute_mode == MUTE_MODE_SOLO){
                mute_mode = MUTE_MODE_SEL;
                indicator(STATUS_IND_MUTE, true);
                part_select = -1;
            } else if(mute_mode == MUTE_MODE_SEL){
                mute_mode = MUTE_MODE_NONE;
                indicator(STATUS_IND_MUTE, false);
                part_select = -1;
                show_part_selection();                                  // Erase part selection dot
            } else {
                mute_mode = MUTE_MODE_NONE;
                g_play_mode = PLAY_REPEAT_TRACK;                        // repeat this track
                indicator(STATUS_IND_REP_TRK, true);
            }
        }
    }
}

static void do_nomute_button(){   // ENTER being held down
    g_play_mode = PLAY_FINISHED;                                        // clear repeat mode
    mute_mode = MUTE_MODE_NONE;
    usermute_all(false);                                                // unmute all
    indicator(STATUS_IND_CLEAR, true);
}

// Read button and dispatch
static void panel_button(){
    uint32_t now_ms = to_ms_since_boot(get_absolute_time());
    ButtonEvent button;
    button = read_button();
    switch (button){
        int32_t mspassed;
        case BTN_EVENT_NONE:
            do_no_button();
            break;

        case BTN_EVENT_NEXT_PUSH:
            nextpushed = to_ms_since_boot(get_absolute_time());         // record when NEXT have pushed
            do_next_button();
            break;

        case BTN_EVENT_NEXT_HOLD:
            mspassed = now_ms - nextpushed;
            if (mspassed > 1250){                                       // holding
                abort_song();                                           // Fast Forward, repeatedly
            }   
            break;

        case BTN_EVENT_PAUSE_PUSH:
            pausepushed = to_ms_since_boot(get_absolute_time());        // record when PAUSE have pushed
            do_pause_button();
            break;

        case BTN_EVENT_PAUSE_HOLD:
            mspassed = now_ms - pausepushed;
            if (mspassed > 2500 && mspassed < 2625 ){                   // holding, abort only once
                abort_song();
            }
            break;

        case BTN_EVENT_PREV_PUSH:
            prevpushed = to_ms_since_boot(get_absolute_time());         // record when PREV have pushed
            do_prev_button();
            break;

        case BTN_EVENT_PREV_HOLD:
            mspassed = now_ms - prevpushed;
            if (mspassed > 1250){                                       // holding
                takeback_song();                                        // Rewind, repeatedly
            }
            break;

        case BTN_EVENT_ENTER_PUSH:
            entpushed = to_ms_since_boot(get_absolute_time());          // record when ENTER have pushed         
            do_enter_button();
            break;

        case BTN_EVENT_ENTER_HOLD:
            if ((now_ms - entpushed) > 1800){                           // holding
                do_nomute_button();                                     // Clear mute status
            }
            break;

        default:
            // nothing to
            break;    
    }
}

// ---------- Player ----------

void init_player(){
    const uint32_t last_play = to_ms_since_boot(get_absolute_time()) - initial_song_millis;
    clear_mixed_screen(false);                          // Clear the screen
    init_panel();                                       // Initialize front panel controls
    parse_song_file();                                  // Parse file header and footer
    init_note_display(numpart);                         // Initialize Apple II like screen
    show_title(song_title_idx);                         // Show song title
    if (g_play_mode == PLAY_PREV && last_play < 1500) {
        // For very short track encountered while navigating back through the history,
        //  maintain the PLAY_PREV behavior.
    } else if (g_play_mode != PLAY_REPEAT_TRACK && g_play_mode != PLAY_REPEAT_ALL) {
        g_play_mode = PLAY_FINISHED;
    }
    speed_mode = SPEED_MODE_CAL;                        // The speed has not been changed manually
    indicator(STATUS_IND_SPEED, false);                 // erase SPEED:nnn
    if (status18[0]==0){                                // if it is empty then
        clear_status18(0, 40);                          // initialize as strings
        status18[40]=0;                                 // with null
    }
    if (status19[0]==0){
        clear_status19(0, 40);
        status19[40]=0;
    }
    tony_karaoke_init();
    start_engine(calculate_paddle_tick(current_paddle_value));
}

void parse_player_ctrlcmd(const char *buffer, uint16_t len){

    if (buffer[0] == '\x03'){                           // Control-C
        clear_cmd_buf();
        abort_play();
        hide_cursor();
        tony_echo('\n');
        tony_echo(prompt_char);
    } else if (buffer[0] == '\x05'){                    // Control-E (ENQ)
        clear_cmd_buf();
        printf(WHO_AM_I); 
    }
}

// Main player function
void player(){
    if (numpart < 1){
        printd("No song file loaded\n");
        return;
    }
    bool karaoke_running = true;
    doublepush = to_ms_since_boot(get_absolute_time()); // Save song start timing
    while(engine_running()){                            // Monitors the "playing" flag
        tud_task();                                     // USB Task
        panel_pot();                                    // Monitor the speed ​​control potentiometer
        if (speed_mode != SPEED_MODE_CAL) do_uncal();   // Update display during UNCAL mode
        panel_button();                                 // Control button handling
        if (!show_advertise) {                          // can overwrite advertisement
            tony_show_dim_msg(0, 18, status18, 0, 0);   // show status on screen 
        }
        update_status19();                              // make help strings
        tony_show_dim_msg(0, 19, status19, 0, 0);       // show help message on screen
        check_command_input() ;                         // Check abort from USB Serial
        if (karaoke_running){
            for (int i = 0; i < 20; i++){
                karaoke_running = tony_karaoke_update();
                sleep_ms(1);                          
            }
            if (!karaoke_running){
                show_title(song_title_idx);             // Show song title again
            }
        } else {
            sleep_ms(20);                               // de-chater
        }
    };
    
    // End of play
    stop_engine();
    show_title(song_title_idx);                         // Show song title again
    printd("Song play finished (Total Ticks:%d)\n", current_song_tick);
    tony_karaoke_cleanup();
}
