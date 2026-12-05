/*
 *   engine.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */
 
#include <stdio.h>              // for serialdebug ports
#include <string.h>             // for memset
#include "hardware/sync.h"      // for save_and_disable_interrupts
#include "pico/stdlib.h"
#include "buffers.h"
#include "serial.h"
#ifdef TONY_MODEL_SANTA_ANA
#include "PSG_driver.h"
#endif
#include "display.h"
#include "direct.h"
#include "player.h"
#include "tony_io.h"
#include "engine.h"

/* 
=============================================================================

    Music Synthesizer Sound Engine

    This is a reimplementation of the core functions of the "PERFORM"
    program for the ALF Music Synthesizer, which is originally written 
    in 6502 machine language.
    
    Detailed information about the original program can be found in 
    ALF's "The Apple Music Synthesizer Owner's Manual".

-------------------------------------------------------------------------------

    Note: 
    Labels from the 6502 version are included to aid understanding, though 
    in this version, they have been replaced by C variables. 
    It is important to note that in the original version, the order in which
    items are arranged in memory carries significant meaning.

    The part mute function, envelope flag byte, extended commands (0xD0 
    through 0xEF) and "Direct Mode" commands (0xF0, 0xF1, 0xF2) are 
    proprietary features and do not exist on the original Apple II version.

    In ALF's PREFORM program, the STOP command does not affect the envelope.
    However, this design leads to an issue where, under certain conditions, 
    the sound does not stop even upon receiving a STOP command. While it is 
    possible to circumvent this problem by placing a rest at the end of the 
    part, Tony ensures that the STOP command reliably initiates the RELEASE 
    phase.

  =============================================================================
*/

// State management for staggered timer interrupts
typedef struct {
    volatile uint8_t count;                     // Current processing count (0 〜 9)
    volatile uint32_t max_interval;             // Calculated maximum interval
    volatile uint16_t user_interval;            // User setting of sub-tick interval
    volatile int64_t interval;                  // Interval setting used for alarm interrupt
} split_timer_t;

// Global
volatile PartState parts[9];                    // Per channel status (envelope, step counter etc.)
volatile uint32_t current_song_tick = 0;
volatile uint32_t initial_song_millis = 0;

// Local
static uint16_t partpos[9];                     // Start position of each part in song data
static volatile split_timer_t g_timer_ctx;      // Timer interrpt status
static volatile uint8_t error_part;             // error status flag from timer interrupt
static volatile bool reroute_flag = false;      // re-routeing notice flag from timer interrupt
static volatile int32_t retempo_value = 0;      // tempo change notice by value from timer interrupt
static volatile int8_t fuzz_detect = -1;        // FUZZ command detect flag/part number
static volatile bool error_stop_flag = false;

// output routing
typedef struct {
    uint8_t pan_index;                          // 0, 1, 2 (0=LEFT, 1=MID, 2=RIGHT)
    uint8_t ch_index;                           // 0, 1, 2 (0=chA, 1=chB, 2=chC)
} SG_Route;

static SG_Route part_routes[9]= {0};            // Part0..8 to Sound Generator module(pan) and it's oscillator(ch) routing

static volatile uint32_t new_tempo = 0;         // new TEMPO setting in us by command in file
static volatile bool noint = false;             // Negrect timer interrupt by software flag
static volatile bool mute_status[9];            // part mute status

static volatile uint32_t current_tempo = 0;     // Latest TEMPO command value in us

static volatile bool playing_now = false;       // Playback-in-progress flag

// Tony Extended Command 0xD0 (sub-tick timer interrupt)
static struct repeating_timer timer;            // Periodic tick timer
static alarm_id_t timerID = -1;                 // Timer ID for one shot sub-tick interrupts

// Tony Extended Commands 0xD1 (Command Length Control)
static volatile uint16_t last_duration[9];                                   // Last duration holder
static volatile uint16_t command_length[9] = {3, 3, 3, 3, 3, 3, 3, 3, 3};    // Command length

// ---------- Speed Calculation ----------

// To ensure music plays at a consistent tempo, the envelope and frequency 
// divider settings for all parts must be processed within a single "tick".
// On the Apple II, this workload often pushed the system to its absolute 
// limit—or even beyond it.
// The Pico, by contrast, operates at such high speeds that it has ample 
// processing headroom. This allows for a design where, while maintaining 
// a stable musical tempo via `repeating_timer` interrupts, the necessary 
// processing tasks are not executed as quickly as possible, but are 
// instead intentionally distributed over time.
//
// In Tony, each tick is divided into 11 time segments for processing.
// Volume envelope control for all parts is handled during the first 
// of these time slots. The frequency divider settings can be distributed 
// evenly across the remaining 9 time slots. The final segment is left 
// unused as a time margin.
// (When configured for the minimum setting, interrupt processing consumes 
// approximately 10% of one tick period and approximately 81.9% when maximum 
// distribution, based on actual measurements.)
//
// The intention behind this is to allow for variations in acoustic 
// interference effects—which can arise depending on whether the oscillator 
// phases are aligned or misaligned.
// Alternatively, rather than distributing the remaining time, it is also 
// possible to concentrate the bulk of the processing into the initial time 
// segment, allowing the settings for all parts to be completed quickly.
// These configurations can be adjusted by using extended commands to 
// specify the amount of time allocated for the processing of each part.
//
// This entire process is encapsulated within `engine.c`, with 
// external operations interacting with the system only in terms 
// of discrete ticks.

// Calculate the max sub-tick timer interval
static void calculate_max_intervals(uint32_t total_us){
    uint32_t saved_irq = save_and_disable_interrupts();

    uint32_t new_max = total_us / 11;                   // Out of 11 time slots, only 10 will be used;
    if (new_max < 1) { new_max = 1; }                   // Limit the minimum

    g_timer_ctx.max_interval = new_max;
    if (g_timer_ctx.user_interval > new_max){
        g_timer_ctx.interval = (int64_t)new_max;        //  Limit the interval whthin max
    } else {
        g_timer_ctx.interval = (int64_t)g_timer_ctx.user_interval;
    }
                                           
    restore_interrupts(saved_irq);
    printd("     [Engine] Max sub-tick interval recalculated = %d / %d\n", new_max, total_us);
}

// Update the sub-tick timer intervals
static void change_intervals(uint16_t requested_interval){
    uint32_t saved_irq = save_and_disable_interrupts();
    
    uint32_t new_interval = requested_interval;
    if (new_interval < 1) { new_interval = 1; }     // Limit the minimum
    g_timer_ctx.user_interval = new_interval;       //  save new user setting value

    if (new_interval > g_timer_ctx.max_interval){
        new_interval = g_timer_ctx.max_interval;   //  Limit the interval whthin max
    }
    g_timer_ctx.interval = (int64_t)new_interval;

    restore_interrupts(saved_irq);
    printd("     [Engine] Change sub-tick interval to = %d (requested %d)\n", new_interval, requested_interval);
}

// Convert paddle value to Pico timer total us value (tick period)
uint32_t calculate_paddle_tick(uint16_t paddle) {
    // The paddle value is based on the Apple II game paddle
    // timer constant (10.7us) but adjusted based on the impression
    if (paddle > 50) {  // Limit the minimum paddle value
        return (uint32_t)(paddle * 120) / 10; 
    } else {
        return (uint32_t)600;
    }
}

// Convert the TEMPO setting value to a Pico timer total us value (tick period)
static uint32_t calculate_tempo_tick(uint16_t tempo) {
    // The tempo parameter is specified in 
    // units of 1/1782000 seconds (561.2ns)
    if (tempo > 1070) { // Limit the minimum TEMPO value
        return (uint32_t)(tempo * 5612UL / 10000UL);
    } else {
        return (uint32_t) 600;
    }
}

// ---------- Parse ----------

// Parse the header to get the number of parts and the start position of each part
static void parse_song_header() {
    
    if (numpart < 1 || numpart > 9) {
        printd("   [Engine] Error: Invalid part count (%d)\n", numpart);
        return;
    }

    printd("     [Engine] Song loaded: %d parts detected.\n", numpart);

    for (int i = 0; i < numpart; i++) {
        uint32_t header_offset = 1 + (i * 2);
        
        uint8_t low_byte  = song_buffer[header_offset];
        uint8_t high_byte = song_buffer[header_offset + 1];
        
        partpos[i] = (high_byte << 8) | low_byte;

        printd("     [Engine] Part %d start position: 0x%04X (%d)\n", i, partpos[i], partpos[i]);
    }
}

// ---------- Playback Control ----------

static void pitch_command(uint8_t part_idx, uint8_t raw_note){
    
    // Apply transpose: Mask the pitch using the upper 8 bits, then add the lower 8 bits

    uint8_t trans_mask = (uint8_t)(parts[part_idx].transpose >> 8);     // 0xFE for ENTRY compatible song or 0xFF for others
    uint8_t trans_add  = (uint8_t)(parts[part_idx].transpose & 0xFF);

    uint8_t final_note = (raw_note & trans_mask) + trans_add;           // Operation strictly using 8 bits

    update_block_position(part_idx, final_note);                        // Reflect the result on screen as well

    // part number to pan and channel conversion
    uint8_t pan = part_routes[part_idx].pan_index;                      // 0=LEFT, 1=MID, 2=RIGHT
    uint8_t ch = part_routes[part_idx].ch_index;                        // 0=chA, 1=chB, 2=chC

    // Output the note number(1oct. = 24step) to the physical driver
    set_pitch(pan, ch, final_note);

    // Copy at the start of a note:
    //   VOLUME, DECAY and SUSTAIN setting values ​are loaded ​into working valiables
    //
    // The pitch command does not reinitialize the CL. 
    // Regardless of the envelope phase in which the pitch command is received, 
    // operation continues from the current CL value.
    parts[part_idx].desired_loudness = parts[part_idx].volume_setting;
    parts[part_idx].down_rate = parts[part_idx].decay_setting;
    parts[part_idx].keep_level = parts[part_idx].sustain_setting;
}

static void go_release(uint8_t part_idx){
    volatile PartState *p = &parts[part_idx];
    p->down_rate = p->release_rate;             // The DECAY rate was copied to down_rate when the note started, now change it to the RELEASE rate
    p->desired_loudness = 0;                    // The target volume of release is 0
    p->keep_level = 0;                          // And once the release is complete, maintain it
}

    //
    // About can_modify() function:
    // 
    // In the "Direct Mode," of Tony, external software can control envelopes by 
    // overriding commands embedded within the music data. To facilitate this, the 
    // execution of commands that modify envelopes within the sound engine is governed 
    // by a flag derived from the first argument of the 'C8' command—a command placed 
    // at the beginning of each part.
    // All envelope-related commands are only effective when the MSB of this parameter 
    // (the "envelope modification disabled" bit) is 0.
    //
    // This flag byte is always cleared during the integrity check (sanity check) 
    // performed after a music file is loaded. Consequently, it has no effect during 
    // normal non direct mode playback.
    //
    // The other bits within this byte indicate that, since the data was loaded into 
    // memory, the corresponding envelope-setting command has been executed at least 
    // once. This signifies that the contents of the `parts[]` variable have been 
    // intentionally modified (rather than simply remaining at their default values).
    //
    // These specifications are unique to Tony and not present in the ALF version.
    //
static bool can_modify(uint8_t part, uint8_t flagbit){
    if ((song_buffer[partpos[part]+1] & (C8_EM_DISABLE | flagbit)) != (C8_EM_DISABLE | flagbit)) {
        song_buffer[partpos[part]+1] |= flagbit;
        return true;
    } else {
        return false;
    }
}            

static void parse_next_command(uint8_t part_idx) {
    while (true) {
        volatile uint16_t pos = parts[part_idx].current_pos;

        // access fault check
        if (pos + 2 >= actual_song_size) {
            mute_all(true);
            playing_now = false;
            noint = true;
            error_part = part_idx;
            error_stop_flag = true;
            return;
        }

        uint8_t cmd = song_buffer[pos];
        uint8_t p_low  = song_buffer[pos + 1];
        uint8_t p_high = song_buffer[pos + 2];
        uint16_t param = (p_high << 8) | p_low;

        // Branch based on the command
        if (cmd <= 0xBF) {

            // --- Pitch command ($00-$BF) ---

            pitch_command(part_idx, cmd);
            if (command_length[part_idx] == 3){
                last_duration[part_idx] = param;                            // Update latest note or rest duration
                parts[part_idx].delay_counter = param;                      // Set the note duration in delay_counter 
                parts[part_idx].current_pos += 3;                           // and advance position to the next command
                return;                                                     // PITCH processing does not chain
            // These shorthand notations below do not exist in ALF    
            } else if (command_length[part_idx] == 2){
                last_duration[part_idx] = (last_duration[part_idx] & 0xFF00) + p_low;   // use last upper half of saved duration
                parts[part_idx].delay_counter = last_duration[part_idx];    
                parts[part_idx].current_pos += 2;                           // and advance position to the next command
                return;                                                     // PITCH processing does not chain
            } else { //command_length[part_idx] == 1
                parts[part_idx].delay_counter = last_duration[part_idx];    // use last duration instead of param
                parts[part_idx].current_pos += 1;                           // and advance position to the next command
                return;                                                     // PITCH processing does not chain
            }
        } else {

            // --- Special commands ($C0 = 192 and above) ---

            switch (cmd) {
                case 0xC0: // REST
                    go_release(part_idx);                                   // REST forces the envelope to RELEASE
                    if (command_length[part_idx] == 3){
                        last_duration[part_idx] = param;                    // Update latest note or rest duration
                        parts[part_idx].delay_counter = param;              // Set the note duration in delay_counter 
                        parts[part_idx].current_pos += 3;                   // and advance position to the next command
                        return;                                             // PITCH processing does not chain
                    // These shorthand notations below do not exist in ALF     
                    } else if (command_length[part_idx] == 2){
                        last_duration[part_idx] = (last_duration[part_idx] & 0xFF00) + p_low;   // use last upper half of saved duration
                        parts[part_idx].delay_counter = last_duration[part_idx];
                        parts[part_idx].current_pos += 2;                   // and advance position to the next command
                        return;                                             // PITCH processing does not chain
                    } else { //command_length[part_idx] == 1
                        parts[part_idx].delay_counter = last_duration[part_idx];    // use last duration instead of param
                        parts[part_idx].current_pos += 1;                   // and advance position to the next command
                        return;                                             // PITCH processing does not chain
                    }

                case 0xC1: // GAP
                    if (can_modify(part_idx, C8_GAP_FLAG)) {
                        parts[part_idx].gap = param;
                    }
                    parts[part_idx].current_pos += 3;
                    continue;                                               // parse next command

                case 0xC2: // TRANSPOSE
                    parts[part_idx].transpose = param;
                    parts[part_idx].current_pos += 3;
                    continue;

                case 0xC3: // ATTACK
                    if (can_modify(part_idx, C8_ATTACK_FLAG)) {
                        parts[part_idx].attack_rate = param;
                    }
                    parts[part_idx].current_pos += 3;
                    continue;

                case 0xC4: // DECAY
                    if (can_modify(part_idx, C8_DECAY_FLAG)) {
                        parts[part_idx].decay_setting = param;
                    }
                    parts[part_idx].current_pos += 3;
                    continue;

                case 0xC5: // VOLUME
                    if (can_modify(part_idx, C8_VOLUME_FLAG)) {
                        parts[part_idx].volume_setting = param;
                    }
                    parts[part_idx].current_pos += 3;
                    continue;

                case 0xC6: // SUSTAIN
                    if (can_modify(part_idx, C8_SUSTAIN_FLAG)) {
                        parts[part_idx].sustain_setting = param;
                    }
                    parts[part_idx].current_pos += 3;
                    continue;

                case 0xC7: // RELEASE
                    if (can_modify(part_idx, C8_RELEASE_FLAG)) {
                        parts[part_idx].release_rate = param;
                    }
                    parts[part_idx].current_pos += 3;
                    continue;

                case 0xC8: // CHANNEL(STEREO)
                    // Routing: Assign sound modules and internal channels to parts
                    part_routes[part_idx].pan_index = (p_high >> 2) & 0x03;     // Phantom image pan Selection (0-2)
                    part_routes[part_idx].ch_index = p_high & 0x03;             // Internal Channel Selection (0-2)
                    reroute_flag = true;
                    parts[part_idx].current_pos += 3;
                    continue;

                case 0xC9: { // CALL
                    // Subroutine call
                    //  calculate return position
                    uint16_t return_pos = parts[part_idx].current_pos + 3;
                    //  find my save space
                    uint32_t save_addr = param + (part_idx * 2);
                    //  save return position in my save space, one byte by one byte
                    song_buffer[save_addr] = (uint8_t)(return_pos & 0xFF);
                    song_buffer[save_addr + 1] = (uint8_t)((return_pos >> 8) & 0xFF);
                    //  calculate subroutine start position and jump there
                    parts[part_idx].current_pos = param + (numpart * 2);
                    continue;
                }

                case 0xCA: { // RETURN
                    // Return from a subroutine
                    //  locate my save space
                    uint32_t save_addr = param + (part_idx * 2);
                    //  reload and construct return position
                    uint8_t r_low  = song_buffer[save_addr];
                    uint8_t r_high = song_buffer[save_addr + 1];
                    //  jump back to return position
                    parts[part_idx].current_pos = (r_high << 8) | r_low;
                    continue;
                }

                case 0xCB: // STOP
                    go_release(part_idx);   // STOP forces the envelope to RELEASE
                    // Part ends; stop updating part_idx for this part
                    return;

                case 0xCC: // TEMPO
                    if (param != 0 && user_preferred_speed == 0){
                        // Apply the new playback speed pre-programmed within the song file
                        new_tempo  = calculate_tempo_tick(param);
                        current_tempo = new_tempo;
                        retempo_value = param;
                    } else { 
                        // param == 0 or user_preferred_speed overrides TEMPO   
                        retempo_value = -param; // means command is disabled
                    }
                    parts[part_idx].current_pos += 3;
                    continue;

                case 0xCD:  // FUZZ (MC1 command)
                    //  The engine always accepts FUZZ commands, 
                    //  but noise generator is used depends on the driver settings
                    if (p_low == 0){
                        parts[part_idx].noise_mask = p_high;
                        fuzz_detect = part_idx; // flag it
                    } 
                    parts[part_idx].current_pos += 3;
                    continue;

                case 0xFB:  // QUATER
                case 0xFC:  // KEY
                case 0xFD:  // TIME
                    // 0xFB (QUATER), 0xFC (KEY), and 0xFD (TIME) are used solely for score display
                    // and do not affect playback, so they are ignored.
                    parts[part_idx].current_pos += 3;
                    continue;

                case 0xFE: // Over Run
                    // This command code is initial value for the subroutine return address storage area.
                    // If this code is executed without returning from a subroutine,
                    // it is treated as the end of the entire performance as the END command.
                case 0xFF: // END
                    mute_all(true);             // stop the sound
                    playing_now = false;        // stop playing
                    noint = true;               // negrect interrupt after end
                    return;
                
                default:
                    // Other undefined commands can be created by using the POKE command in the ALF's editor.
                    // In Tony, extended commands are implemented using this undefined area as follows:
                    //
                    //　Command 0xD0..0xDF: Engine functions
                    //          0xE0..0xEF: Driver functions
                    //          0xF0..0xF2: Other special functions
                    //
                    // Please note that these are unique commands not found in ALF.
                    // ----------------------------------------------------------------------------------------
                    //
                    // The range from 0xD0 to 0xDF is configuration commands related to engine operation.
                    if ((cmd>=0xD0) && (cmd<=0xDF)){
                        switch (cmd) {
                            case 0xD0:  // Sub-tick Interval
                                // The sub-tick interval distributes the execution timing of frequency-divider 
                                // setting commands for the driver across the duration of a tick.
                                // The unit is microseconds (µs); a value of 0 results in intensive processing 
                                // in the shortest possible time, while a value of 65535 results in maximum distribution.
                                change_intervals(param);
                                parts[part_idx].current_pos += 3;
                                continue;
                    
                            case 0xD1:  // Command Length for Short-hand Command
                                // The Command Length specifies how many bytes the following single note or rest consists of.
                                // (applicable to commands in the 0x00-0xC0 range; other commands are excluded) 
                                // The default value is 3. If the value is 1 or 2, the 'Duration' parameter reuses 
                                // the value from the previous command save in last_duration.
                                // This command can only be used with .ton files that do not contain subroutines; 
                                // it is not compatible with ALF files.
                                if (param >= 1 && param <= 3){
                                    command_length[part_idx] = param;
                                }
                                parts[part_idx].current_pos += 3;
                                continue;
                                
                            // Other commands are not implemented at this time
                        }
                        parts[part_idx].current_pos += 3;
                        continue;
                    //
                    // The range from 0xE0 to 0xEF is passed to the driver as extended commands.
                    } else if ((cmd>=0xE0) && (cmd<=0xEF)){
                        uint8_t pan = part_routes[part_idx].pan_index;  // 0=LEFT, 1=MID, 2=RIGHT
                        uint8_t ch = part_routes[part_idx].ch_index;    // 0=chA, 1=chB, 2=chC
                        tec_command(pan, ch, cmd, param);
                        parts[part_idx].current_pos += 3;
                        continue;
                    //    
                    // The range from 0xF0 to 0xF2 is used for special commands dedicated to "Direct Mode".
                    // This mode is enabled via external control over USB, and notes based on internally 
                    // generated song data are triggered in real time. Please refer to direct.c for details.
                    } else if ((cmd>=0xF0) && (cmd<=0xF2)){
                        if (direct_mode) {
                            switch (cmd) { 
                                case 0xF0:  // NOTE_OFF (REST infinite duration)
                                    parts[part_idx].desired_loudness = 0;
                                    parts[part_idx].down_rate = parts[part_idx].release_rate;
                                    parts[part_idx].keep_level = 0;
                                    infinite_note[part_idx] = -1;           // non-zero value allows an external program to control the note-on timing
                                    parts[part_idx].delay_counter = 0;      // clear normal duration counter
                                    parts[part_idx].current_pos += 3;
                                    return;

                                case 0xF1:  // NOTE_ON (PITCH infinite duration)
                                    pitch_command(part_idx, p_low);         // use param(L) as raw pitch
                                    infinite_note[part_idx] = 1;            // do not count duration to allow other programs to control note-off
                                    parts[part_idx].delay_counter = 0;      // clear normal duration counter
                                    parts[part_idx].current_pos += 3;
                                    return;

                                case 0xF2:  // LOOP
                                    parts[part_idx].current_pos -= 6;       // take back current_pos - 6
                                    continue;

                                default: /* no one must come here */ break;
                            }
                        } else { // F0 through F2 are ignored unless Direct Mode is enabled
                            parts[part_idx].current_pos += 3;
                            continue;
                        }
                    } else { // Truly undefined
                        parts[part_idx].current_pos += 3;
                        continue;
                    }
            } // end switch
        } // end cmd > 0xBF
    } // end parser while
}


// ---------- Envelope Control ----------

static void update_envelope(uint8_t part_idx) {
    volatile PartState *p = &parts[part_idx];

    // ADSR control based on the 16-bit magnitude relationship between "CL (current value)" and "DL (target value)"

    //    This control logic does not use a variable to represent the envelope phase; 
    //    instead, it advances the state based on the relative magnitude of
    //    the current volume(CL) and the target volume(DL).

    // CL < DL: When the current value is less than the target value, the current volume should be increased (during ATTACK)
    if (p->current_loudness < p->desired_loudness) {
        uint32_t next = (uint32_t)p->current_loudness + p->attack_rate;     // Calculate the estimated result with the ATTACK rate added
        if (next >= p->desired_loudness) {                                  // 　If it exceeds or equal to the target value,
            p->current_loudness = p->desired_loudness;                      // 　　limit the current value to the ATTACK target value
            p->desired_loudness = p->keep_level;                            // 　　and the next target will be SUSTAIN level (means entering DECAY)
        } else {                                                            // 　If the value does not reach the target value
            p->current_loudness = (uint16_t)next;                           // 　　continue the ATTACK
        }
    }

    // CL > DL: When the current value is greater than the target value, the current volume should be decreased (during DECAY or RELEASE)
    else if (p->current_loudness > p->desired_loudness) {
        int32_t next = (int32_t)p->current_loudness - p->down_rate;         // Calculate the estimated result with the DOWN rate subtracted
        if (next <= (int32_t)p->desired_loudness) {                         // 　If it is less than or equal to the target value
            p->current_loudness = p->desired_loudness;                      // 　　limit the current value to the SUSTAIN or RELEASE
            p->desired_loudness = p->keep_level;                            // 　　and the next target will be SUSTAIN or RELEASE level
        } else {                                                            // 　If the value does not reach the target value
            p->current_loudness = (uint16_t)next;                           // 　　continue to attenuate
        }
    }

    // If the current value equals the target value, the current volume should be maintained (during SUSTAIN or after RELEASE)
    else {  
        if (p->current_loudness == p->desired_loudness) {
            p->desired_loudness = p->keep_level;                            // Keep that level (= 0 after RELEASE)
        }
    }

    // Output to sound source (scale 0–65535 to 0–255)
    uint8_t out_loudness = p->current_loudness >> 8;
    uint8_t noise = p->noise_mask;
    uint8_t pan = part_routes[part_idx].pan_index;                          // 0=LEFT, 1=MID, 2=RIGHT
    uint8_t ch = part_routes[part_idx].ch_index;                            // 0=chA, 1=chB, 2=chC

    if (mute_status[part_idx]) {
        set_loudness(pan, ch, 0, 0);                                        // part mute
    } else {
        set_loudness(pan, ch, out_loudness, noise);
    }
    update_block_color(part_idx, out_loudness);                             // Also display on the screen
}

static void update_tick(uint8_t part_idx) {
   volatile PartState *p = &parts[part_idx];

    // GAP: go RELEASE forcibly when the remaining playback time (delay_counter) equals the GAP setting
    if (p->delay_counter == p->gap) {
        go_release(part_idx);
    }

    // Score progression
    if (p->delay_counter > 0) {
        p->delay_counter--;
    }
    if (infinite_note[part_idx] == 0){          // not infinite note (infinite note is used in direct mode)
        if (p->delay_counter == 0) {            // go next command by delay count (always 0 in Direct mode)
            parse_next_command(part_idx);
        }
    }
}

/*
    About playback speed settings

    The timer setting value that determines playback speed is expressed in microseconds, 
    but it can be modified via several different paths.
   
    The first is the timer value specified by player.c as an argument to the start_engine()
    function; this serves as the initial timer setting when playback begins.
    In the case of the Apple II, this corresponds to the speed set via a paddle controller 
    just before music playback begins—in other words, it indirectly reflects the "Suggested 
    Speed" recorded in the ALF file.
    In Tony, this pre-performance procedure is not used; instead, the settings within the 
    file are translated directly and applied.

    The second involves setting changes triggered by the TEMPO command embedded in the 
    music file. This value follows the ALF format, with a unit of 1/1,782,000 of a second.
    On synthesizer boards for the Apple II, this command is used to set the tempo in 
    "timing mode"—a mode that reduces the number of simultaneous voices to allow the hardware 
    timer to control the tempo insted of game paddle. In "Tony," however, this process is 
    handled via software; while it does not affect the number of simultaneous voices, the 
    `user-preferred speed` setting may take precedence over it.

    When this command is encountered during command interpretation within the timer interrupt,
    the engine converts the parameter into microseconds and stores it in both `new_tempo` and
    `current_tempo`. Additionally, the original (pre-conversion) parameter accompanying the 
    command is stored in `retempo_value`, along with a sign indicator used for debugging the
    command's execution state. 
    Subsequently, `new_tempo` is applied as the new timer setting just before exiting the 
    callback function, after which it immediately reverts to zero. 
    `current_tempo` is retained to handle queries regarding the current setting (as defined 
    by commands within the music file).

    The third path is a change made via the `change_speed()` function.
    This enables variable-speed playback based on the current reading of a potentiometer,
    achieving an effect similar to manipulating a paddle controller during playback on the 
    Apple II version. Timer adjustments are handled through the `new_tempo` variable.
    This change is temporary—effective only during playback—and is not based on settings 
    loaded from a file. However, `player.c` includes a feature to save this value as the 
    "user-preferred speed," allowing that speed to be applied automatically during subsequent
    playbacks.
    
    While the player.c manages multiple speed settings for the song with a defined order of 
    precedence, the engine always treats the setting that most recently accessed the timer 
    as the active one.
*/

static int64_t alarm_callback(alarm_id_t id, void *user_data) { 
    if (g_timer_ctx.count == 0){                        // The first alarm interrupt            
        for (int i = 0; i < numpart; i++) {           // This took around 93uS when using 9 parts
            update_envelope(i);                         // Envelope Control for all parts
        }
    } else {
        uint8_t part = g_timer_ctx.count - 1;
        if(part < numpart){                           // Takes 20 to 30 µs per part but only when parsing commands
            update_tick(part);                          // Duration Control, one part at a time x 9 times
            set_gray_attrib(part, mute_status[part]);   // Reflect the mute status on the screen
        }
        // Ends upon reaching 10 times
        if (g_timer_ctx.count >= 9) {
            timerID = -1;
            return 0;                                   // Won't set any more alarms
        }
    }
    g_timer_ctx.count++;
    return -g_timer_ctx.interval; 
}

static bool tick_callback(struct repeating_timer *t) {
    if (timerID != -1) { cancel_alarm(timerID); timerID = -1; } // This shouldn't happen
    if (noint) { return true; }                                 // negrect timer interrupt to pause engine
    if (new_tempo != 0){
        calculate_max_intervals(new_tempo);                         // calculate sub-tick intervals
        t->delay_us = -(int64_t)new_tempo;                      // set timer by TEMPO command
        new_tempo = 0;
    }    
    current_song_tick++;
    g_timer_ctx.count = 0;
    timerID = add_alarm_in_us(0, alarm_callback, NULL, true);   // Immediately Trigger the next alarm
    return true;
}

// ---------- Song Play ----------

static void init_engine() {
    parse_song_header();                            // Parse file header
    for (int i = 0; i < numpart; i++) {
        // Clear all per-part envelope settings
        parts[i].current_pos = partpos[i];          // Current buffer read position (initialized with partpos[i])
        parts[i].delay_counter = 0;
        parts[i].transpose = 0;
        parts[i].down_rate = 0;
        parts[i].desired_loudness = 0;
        parts[i].keep_level = 0;
        parts[i].current_loudness = 0;
        parts[i].noise_mask = 0;
        // Envelope settings
        if ((song_buffer[partpos[i]+1] & 0x80) == 0){   // check envelope modification disable bit before clear
            parts[i].gap = 0;
            parts[i].attack_rate = 0;
            parts[i].decay_setting = 0;
            parts[i].sustain_setting = 0;
            parts[i].release_rate = 0;
            parts[i].volume_setting = 0;
        }
    }
    // Latest TEMPO setting by command
    current_tempo = 0;

    // Initialize command length and output routing table
    for (int i = 0; i < 9; i++) {
        // Initialize Command length
        command_length[i] = 3; 
        last_duration[i] = 1;   // fail safe
        // Initialize route
        part_routes[i].pan_index = i / 3;
        part_routes[i].ch_index = i % 3;
    }

    printd("     [Engine] Playback states initialized for %d parts.\n", numpart);
}

// initialize and start song play
void start_engine(uint32_t tick_us) {
    open_driver();
    init_engine();                          // Initialize engine
    new_tempo = 0;
    reroute_flag = false;
    error_stop_flag = false;
    current_song_tick = 0;
    initial_song_millis = to_ms_since_boot(get_absolute_time());
    playing_now = true;                     // set now playing flag
    calculate_max_intervals(tick_us);       // prepare and start the timer
    change_intervals(65535);                // set default to maximum intervals
    add_repeating_timer_us(-(int64_t)tick_us, tick_callback, NULL, &timer);     // start timer
}

// change speed
void change_speed(uint32_t new_tick_us) {
    if (new_tick_us < 600) new_tick_us = 600;
    new_tempo = new_tick_us;                // applied at the end of the current tick
}

// Mute, Unmute or Alt-mute selected part
bool part_mute(uint8_t part, MuteOption option){
    bool new_stat = !mute_status[part];
    if (option == MUTE_OPTION_OFF){
        new_stat = false;
    } else if (option == MUTE_OPTION_ON){
        new_stat = true;
    }
    mute_status[part] = new_stat;
    for (int i = 0; i < 9; i++){
        if (mute_status[i]) {
            return true;
        } 
    }
    return false;
}

// pause song play
void pause_engine(bool dopause, bool mute_on_pause){
    if (dopause){
        printd("     [Engine] PAUSE   ");
        noint = true;
        mute_all(mute_on_pause);
    } else {
        printd("     [Engine] UN-PAUSE");
        noint = false;
        mute_all(false);
    }    
}

void pause_alt_engine(){
    if (noint){
        printd("     [Engine] UN-PAUSED");
        noint = false;
        mute_all(false);
    } else {
        printd("     [Engine] PAUSED   ");
        noint = true;
        mute_all(true);
    }
}

// terminate song play
void stop_engine(){
    playing_now = false; 
    if (timerID != -1) { cancel_alarm(timerID); timerID = -1; }
    cancel_repeating_timer(&timer);
    noint = false;
    close_driver();
}

bool engine_running(){

    if (error_stop_flag){
        printd("     [Engine] ABEND: Part %d index fault\n", error_part);
        error_stop_flag = false;
    }

    if (reroute_flag){      // debug print routing info
        printd("     [Engine] Rerouting: ");
        for (int i = 0; i < numpart; i++){
            printd("%d%d ", part_routes[i].pan_index, part_routes[i].ch_index);
        }
        printd("\n");
    }
    reroute_flag = false;

    if (fuzz_detect >= 0){  // FUZZ command detected
        printd("     [Engine] FUZZ command detected in part %d\n", fuzz_detect);
        fuzz_detect = -1;
    }

    if (retempo_value > 0){  // debug print TEMPO info
        printd("     [Engine] Tempo command received: %d\n", retempo_value);
    } else if (retempo_value < 0){
        printd("     [Engine] Tempo command discarded (%d)\n", -retempo_value);
    }
    retempo_value = 0;

    return playing_now;
}

uint32_t get_current_tempo(){
    return current_tempo;
}
