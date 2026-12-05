/*
 *   PSG_driver.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <stdio.h> // for serialdebug ports
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "serial.h"
#include "PSG_driver.h"
#include "buffers.h"
#include "note_table.h"

//********************************************************
//
//      Pitch and Loudness Driver
//      for Tony sound engine
//
//      Hardware: AY-3-8910 PSG * 3 (Santa Ana)
//
//********************************************************
// open_driver()
// Performs all necessary hardware initialization and 
// prepares to produce sound simply by setting the 
// pitch and volume.
//
// mute_all(bool mute)
// This function allow for the temporary stopping and 
// resuming of output while preserving the current 
// loudness settings. 
// If the hardware does not support this functionality,
// please implement it by software.
//
// set_pitch(uint8_t pan, uint8_t channel, uint8_t note)
// This function accepts a note value based on 24-EDO 
// tuning (in quarter-tone increments) and converts it 
// to a division ratio using the data in note_table.c.
// The obtained unsigned 16-bit frequency division ratio 
// is set for the oscillator of the specified output.
//
// set_loudness(uint8_t pan, uint8_t channel, uint8_t loudness, bool noise)
// This function sets the output volume for the specified 
// output using an unsigned 8-bit value. 
// Conversion of the specified volume to the hardware 
// resolution is performed within this driver.
// if noise is True, white noise with period specified by
// note(pitch) selected for output insted of normal tone.
//
// tec_command(uint8_t cmd, uint16_t param)
// This function handles Tony-specific extended commands 
// assigned to the 0xE0–0xEF range, which is undefined in 
// the ALF specification. 
// All extended commands are disabled by default and are 
// enabled only when a valid signature is specified as a 
// parameter for command 0xE0.
// The signature for this driver is "38910"(0x97FE) in binary.
// 
// close_driver()
// This function turns off the sound for all channels.
//
//********************************************************

// Connections
#define PSG_BC1_PIN 17      // -> 74HCT244 pin13 -> 74HCT244 pin7
#define PSG_BDIR_PIN 18     // -> 74HCT244 pin8  -> 74HCT244 pin12 
#define PSG_CLK_PIN 21      // -> 74HCT244 pin4  -> 74HCT244 pin16
#define PSG0_A9_PIN 19      // -> 74HCT244 pin6  -> 74HCT244 pin14
#define PSG1_A9_PIN 20      // -> 74HCT244 pin15 -> 74HCT244 pin5
#define PSG2_A9_PIN 22      // -> 74HCT244 pin17 -> 74HCT244 pin3
#define PSG_SRCLK_PIN 11    // 74HCT164 CLK
#define PSG_SRDAT_PIN 16    // 74HCT164 DAT

// AY-3-8910 BUS STATE
#define IAB 2
#define DWS 6
#define INTAK 7

static uint8_t reg7_status[3];                      // Preparation for future loudness manipulation functionality

// Microtone and Periodic Noise Enable Status for TEC
static uint8_t unmute_bits[3] = {0x38, 0x38, 0x38}; // current unmute control word for reg#7
static uint8_t microtone[3] = {0};                  // Microtone Enable Flag, one element for each PSG, one bit per channel
static uint8_t noisegen[3] = {0};                   // Noise generator Enable Flag, one element for each PSG, one bit per channel
static uint16_t divisor_table[12] = {19, 18, 17, 16, 15, 14, 13, 12, 11, 10, 9, 8}; // system micro tonal pitch table
static uint8_t noise_period[12] = {11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0};           // system noise period table

// TEC commands
static bool TEC_enabled = false;    // extended command enable flag 
static uint8_t fuzz_flag = 0;       // MC1 FUZZ command is active or not controlled by TEC 0xE4(FUZZ Enable)

// Loudness Table
static const uint16_t volume_map[256] = {
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
     1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
     2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 
     3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 
     4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 
     5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 
     6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6,
     7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
     8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
     9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
    10,10,10,10,10,10,10,10,10,10,10,10,10,10,10,10, 
    11,11,11,11,11,11,11,11,11,11,11,11,11,11,11,11, 
    12,12,12,12,12,12,12,12,12,12,12,12,12,12,12,12, 
    13,13,13,13,13,13,13,13,13,13,13,13,13,13,13,13, 
    14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,14, 
    15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15
};

static void set_PSG_bus(int8_t psg, uint8_t bstate) {
    uint32_t mask = 0;
    uint32_t values = 0;

    // mask for DC1 and BDIR
    mask |= (1ul << PSG_BC1_PIN) | (1ul << PSG_BDIR_PIN);
    
    switch(bstate) {
    case IAB:
        // values = 0（BC1=0, BDIR=0）
        break;
    case DWS:
        values |= (1ul << PSG_BDIR_PIN); // BC1=0, BDIR=1
        break;
    case INTAK:
        values |= (1ul << PSG_BC1_PIN) | (1ul << PSG_BDIR_PIN); // BC1=1, BDIR=1
        break;
    default:
        break;
    }

    // mask for PSG select
    mask |= (1ul << PSG0_A9_PIN) | (1ul << PSG1_A9_PIN) | (1ul << PSG2_A9_PIN);

    switch(psg) {
    case 0:
        // Select PSG0 only, values for others are H
        values |= (1ul << PSG1_A9_PIN) | (1ul << PSG2_A9_PIN);
        break;
    case 1:
        // Select PSG1 only, values for others are H
        values |= (1ul << PSG0_A9_PIN) | (1ul << PSG2_A9_PIN);
        break;
    case 2:
        // Select PSG2 only, values for others are H
        values |= (1ul << PSG0_A9_PIN) | (1ul << PSG1_A9_PIN);
        break;
    default:
        // deselect all
        values |= (1ul << PSG0_A9_PIN) | (1ul << PSG1_A9_PIN) | (1ul << PSG2_A9_PIN);
        break;
    }

    gpio_put_masked(mask, values);
    sleep_us(1);
}

static void psg_bus_write(uint8_t data){
   for (int i = 0; i < 8; i++) {
        // set from MSB
        gpio_put(PSG_SRDAT_PIN, (data & (0x80 >> i)) ? 1 : 0);
        asm volatile("nop");    
        gpio_put(PSG_SRCLK_PIN, true);      // Make Positive edge to shift in
        asm volatile("nop"); 
        gpio_put(PSG_SRCLK_PIN, false);     // Return CLK to low
        asm volatile("nop"); 
    }
}

static void set_PSG_reg(uint8_t psg, uint8_t reg, uint8_t data) {
    set_PSG_bus(-1, IAB);           // bus idle
    psg_bus_write(reg);
    set_PSG_bus(psg, INTAK);
    set_PSG_bus(psg, IAB);
    psg_bus_write(data);
    set_PSG_bus(psg, DWS);
    set_PSG_bus(psg, IAB);
    set_PSG_bus(-1, IAB);           // bus idle

    if (reg == 7){                  // keep reg7 status in memory for bit access
        reg7_status[psg] = data;
    }    
}

void mute_all(bool mute) {
    if (mute){
        set_PSG_reg(0, 7, 0x3F);    // PSG0, Reg#7, Noise OFF + Tone OFF
        set_PSG_reg(1, 7, 0x3F);    // PSG1, Reg#7, Noise OFF + Tone OFF
        set_PSG_reg(2, 7, 0x3F);    // PSG2, Reg#7, Noise OFF + Tone OFF
        printd("       [Driver] MUTE ALL\n");
    } else {
        set_PSG_reg(0, 7, unmute_bits[0]);    // PSG0, Reg#7, Noise and Tone enable bits
        set_PSG_reg(1, 7, unmute_bits[1]);    // PSG1, Reg#7, Noise and Tone enable bits
        set_PSG_reg(2, 7, unmute_bits[2]);    // PSG2, Reg#7, Noise and Tone enable bits
        printd("       [Driver] UN-MUTE ALL\n");
    }
}

void open_driver() {
    gpio_init(PSG0_A9_PIN);
    gpio_put(PSG0_A9_PIN, true);        // Ensure A9 of PSG0 stays high
    gpio_set_dir(PSG0_A9_PIN, GPIO_OUT);

    gpio_init(PSG1_A9_PIN);
    gpio_put(PSG1_A9_PIN, true);        // Ensure A9 of PSG1 stays high
    gpio_set_dir(PSG1_A9_PIN, GPIO_OUT);

    gpio_init(PSG2_A9_PIN);
    gpio_put(PSG2_A9_PIN, true);        // Ensure A9 of PSG2 stays high
    gpio_set_dir(PSG2_A9_PIN, GPIO_OUT);

    gpio_init(PSG_BC1_PIN);
    gpio_put(PSG_BC1_PIN, false);
    gpio_set_dir(PSG_BC1_PIN, GPIO_OUT);

    gpio_init(PSG_BDIR_PIN);
    gpio_put(PSG_BDIR_PIN, false);      
    gpio_set_dir(PSG_BDIR_PIN, GPIO_OUT);   // IAB
  
    gpio_init(PSG_SRCLK_PIN);
    gpio_put(PSG_SRCLK_PIN, false);
    gpio_set_dir(PSG_SRCLK_PIN, GPIO_OUT);  // 74HCT164 CLK

    gpio_init(PSG_SRDAT_PIN);
    gpio_put(PSG_SRDAT_PIN, false);
    gpio_set_dir(PSG_SRDAT_PIN, GPIO_OUT);  // 74HCT164 B
   
    clock_gpio_init(
        PSG_CLK_PIN,
        CLOCKS_CLK_GPOUT0_CTRL_AUXSRC_VALUE_CLK_SYS,
        GPIO_CLOCK_DIVISOR
    );  // GPOUT0: clock for PSG

    printd("       [Driver] I/O Port initialized\n");

    sleep_ms(5);        // power on RESET delay
    
    mute_all(false);    // unmute all channel
}

// Undo all tec command effect
static void undo_tec(){
    TEC_enabled = false; 
    
    // Undo 0xE1 effect
    for (int i = 0; i < 3; i++){
        microtone[i] = 0;
        noisegen[i] = 0;
        unmute_bits[i] = 0x38;
    } 
    mute_all(false);
    // Undo 0xE2, 0xE3 effect
    for (int i = 0; i < 12; i++){
        divisor_table[i] = 19 - i;
        noise_period[i] = 11 - i;
    }
}

int tec_command(uint8_t pan, uint8_t channel, uint8_t cmd, uint16_t param){
    // returns 0 = NG, 1 = OK
    switch (cmd) {
        case 0xE0:  // Enable or Disable TEC
            if (param == TEC_SIGNATURE){ 
                if (!TEC_enabled){
                    TEC_enabled = true;
                    printd("       [Driver] TEC Enabled\n");
                } 
                return 1;  // my signature

            } else if (param == 0){ // Signature 0 is reserved to turn off TEC mode
                if (TEC_enabled){
                    TEC_enabled = false;
                    printd("       [Driver] TEC Disabled\n");
                }
                return 1;  // special signature 0
            }
            printd("       [Driver] Unknown TEC Signature: %d (Ignored)\n", param);
            return 0; // unknown signature

        
        case 0xE1:  // Noise & Tone
            if (!TEC_enabled) { return 0; }
            // microtone and noise enable flags
            uint8_t tone_on  = (param >> 1) & 1;                // param.b1 = Microtone Enable
            uint8_t noise_on = param & 1;                       // Param.b0 = Noise Enable
            microtone[pan] = (microtone[pan] & ~(1 << channel)) | (tone_on << channel);
            noisegen[pan] = (noisegen[pan] & ~(1 << channel)) | (noise_on << channel);

            // prepare unmute bits
            switch (param & 0x3){
                case 0: // Microtone OFF, Noise OFF, Normal Tone ON = Noise OFF(1) Tone ON(0)
                    unmute_bits[pan] |= (1 << (channel + 3));   // Noise OFF
                    unmute_bits[pan] &= ~(1 << channel);        // Tone ON
                    break;

                case 1: // Microtone OFF, Noise ON, Normal Tone OFF = Noise ON(0), Tone OFF(1)
                    unmute_bits[pan] &= ~(1 << (channel + 3));  // Noise ON
                    unmute_bits[pan] |= (1 << channel);         // Tone OFF
                    break;

                case 2: // Microtone ON, Noise OFF, Normal Tone OFF = Noise OFF(1), Tone ON(0)
                    unmute_bits[pan] |= (1 << (channel + 3));   // Noise OFF
                    unmute_bits[pan] &= ~(1 << channel);        // Tone ON
                    break;

                case 3: // Microtone ON, Noise ON, Normal Tone OFF = Noise ON(0), Tone ON(0)
                    unmute_bits[pan] &= ~(1 << (channel + 3));  // Noise ON
                    unmute_bits[pan] &= ~(1 << channel);        // Tone ON
                    break;
            }

            mute_all(false);
            
            printd("       [Driver] TEC E1 pan=%d, ch=%d, mode=%d received\n", pan, channel, param);
            return 1;

        case 0xE2:  // Set Noise table
            if (!TEC_enabled) { return 0; }
            {
                uint8_t index = (param >> 8) & 0xFF;
                uint8_t period = param & 0x1F;
                if (index < 12) {
                    noise_period[index] = period;
                    printd("       [Driver] TEC E2 index:%d period:%d\n", index, period);
                }
            }
            return 1;

        case 0xE3:  // Set Division table
            if (!TEC_enabled) { return 0; }
            {
                uint8_t index = (param >> 12) & 0x0F;
                uint16_t div_ratio = param & 0x0FFF;
                if (index < 12) {
                    divisor_table[index] = div_ratio;
                    printd("       [Driver] TEC E3 index:%d div:%d\n", index, div_ratio);
                }
            }
            return 1;

        case 0xE4:  // FUZZ Enable
            if (!TEC_enabled) { return 0; }
            {
                // Undo 0xE1 noise effect before use
                for (int i = 0; i < 3; i++){
                    noisegen[i] = 0;
                    unmute_bits[i] = 0x38;
                } 
                fuzz_flag = param;
                mute_all(false);   
                printd("       [Driver] TEC E4 pan=%d, ch=%d, mode=%d received\n", pan, channel, param);
            }
            return 1;

        default:
            printd("       [Driver] Unknown TEC\n");
            return 0;   
    }
}

static void set_microtonal_pitch(uint8_t pan, uint8_t channel, uint16_t pitch){
    // Select freq register chA: reg0/1, chB: reg2/3, chC: reg4/5
    uint8_t freq_reg_low  = channel * 2;
    uint8_t freq_reg_high = freq_reg_low + 1;

    if (pitch > 0xFFF) {
        printd("       [Driver] Error: Pitch out of range: %04x\n",pitch);
    }    
    // Write Lower 8bit Freq (Fine Tune)
    set_PSG_reg(pan, freq_reg_low, pitch & 0xFF);
    // Write Upper 4bit Freq (Coarse Tune)
    set_PSG_reg(pan, freq_reg_high, (pitch >> 8) & 0x0F);
}

static void set_quartertonal_pitch(uint8_t pan, uint8_t channel, uint16_t note){
    // Divide by 24 to split into the octave value (quotient) and table index (remainder)
    uint8_t octave = note / 24;
    uint8_t note_index = note % 24;

    // Determine the 16-bit frequency division ratio for the base octave
    uint32_t pitch_val = note_table[note_index];                        // 24 elements = 1/4-tone steps (50cent)

    if (octave > 0) {
        uint32_t round_bit = 1UL << (octave - 1);                       // Add the bit for overflow detection prior to the shift
        pitch_val = (pitch_val + round_bit) >> octave;                  //  then right-shift (rounding to the nearest integer)  
    }

    uint16_t micropitch = (pitch_val > 0xFFFF) ? 0xFFFF : (uint16_t)pitch_val;

    set_microtonal_pitch(pan, channel, micropitch);
}

void set_pitch(uint8_t pan, uint8_t channel, uint8_t note){
    if (pan > 2) return;            // 0=LEFT OUTPUT, 1=MID OUTPUT, 2=RIGHT OUTPUT
    if (channel > 2) return;        // OSC number in each module

    uint8_t ch_mask = (1 << channel);
    uint8_t idx = (note % 24) / 2;

    // Normal
    if (((microtone[pan] | noisegen[pan]) & ch_mask) == 0) {
        // Normal Mode : Sets the standard quarter-tone scale
        set_quartertonal_pitch(pan, channel, note);
        return;
    }

    // Microtone
    if (microtone[pan] & ch_mask){
        // When Microtone mode is enabled: Refer to the table
        uint16_t pitch = divisor_table[idx];
        set_microtonal_pitch(pan, channel, pitch);
    } 

    // Noise
    if (noisegen[pan] & ch_mask){
        // When Noise mode is enabled: Refer to the noise period table
        uint8_t period = noise_period[idx];
        set_PSG_reg(pan, 6, period & 0x1F);         // set noise period
    }
}

void set_loudness(uint8_t pan, uint8_t channel, uint8_t loudness, uint8_t noise) {

    if (pan > 2) return;            // 0=LEFT OUTPUT, 1=MID OUTPUT, 2=RIGHT OUTPUT
    if (channel > 2) return;        // OSC number in each module

    if (fuzz_flag){                 // FUZZ command enabled?
        if (noise == 0x60){         // and also FUZZ ON commes?
            noisegen[pan] = (noisegen[pan] | (1 << channel));
            unmute_bits[pan] &= ~(1 << (channel + 3));  // Noise ON
            unmute_bits[pan] |= (1 << channel);         // Tone OFF
        } else {
            noisegen[pan] = (noisegen[pan] & ~(1 << channel));
            unmute_bits[pan] |= (1 << (channel + 3));   // Noise OFF
            unmute_bits[pan] &= ~(1 << channel);        // Tone ON
        }
        // *** Time Critical *** Do not printd here
        set_PSG_reg(pan, 7, unmute_bits[pan]);          // update psg with unmute_bits
    }
    // Select volume register chA: Reg8, chB: Reg9, chC: Reg10
    uint8_t vol_reg = 8 + channel;

    // Find nearest 4bit value
    uint8_t psg_vol = volume_map[loudness] &0x0f;

    // Write Volume to PSG
    set_PSG_reg(pan, vol_reg, psg_vol);
}

void close_driver(){
    mute_all(true);
    for (uint8_t i = 0; i < 9; i++){
        set_loudness(i/3, i%3, 0, false) ;    // minimum volume for all ch
    }
    undo_tec();         // turn off TEC command effect
}
