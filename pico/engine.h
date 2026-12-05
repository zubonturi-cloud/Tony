#pragma once

typedef enum {
    MUTE_OPTION_OFF = 0,
    MUTE_OPTION_ON,
    MUTE_OPTION_ALT
} MuteOption;

// Per-channel envelope/sequence management
typedef struct {
    volatile uint16_t current_pos;       // Current buffer read position (initialized with partpos[i])

    // --- Variables related to envelope control  ---
       
    // Parameters updated as needed via configuration commands
    // 　The labels and addresses in the comments are the variables used in the 6502 machine code
    //   listed in the ALF Music Synthesizer manual.
    // 　The CHAN ($AB6) channel indicator (for stereo settings) is omitted here because it uses part_routes[9].

    volatile uint16_t delay_counter;    // TIME ($AA6)      - Remaining duration of the note (Time Remaining)
    volatile uint16_t gap;              // GAP ($AA8)       - Release start timing based on the delay_counter

    volatile uint16_t transpose;        // TRANS ($AAA)     - Transpose mask (upper 8 bits) and addition value (lower 8 bits)
    volatile uint16_t attack_rate;      // ATTACK ($AAC)    - Attack rate (rate of initial volume increase)
    volatile uint16_t release_rate;     // RELEAS ($AB4)    - Release rate (rate of volume decrease after release begins)

    // Envelope parameters set via respective commands and copied to when a pitch command (note) is executed
    volatile uint16_t decay_setting;    // DECAY ($AAE)     - Decay rate (the rate of volume decreases after the attack phase)
    volatile uint16_t volume_setting;   // VOLUME ($AB0)    - Maximum volume level reached during the attack phase
    volatile uint16_t sustain_setting;  // SUSTAIN ($AB2)   - Sustain level (the level to keep after decay phase)

    // Working variables copied from the settings above and used during envelope control
    volatile uint16_t down_rate;        // DOWN ($ABA)      - Rate of volume decrease during decay/release
    volatile uint16_t desired_loudness; // DESIRE ($ABC)    - Target volume (DL:Desired Loudness)
    volatile uint16_t keep_level;       // CURSUS ($ABE)    - Volume level to keep during the sustain or after the release phase

    // Noise output mask found in MC1 synthesizer
    volatile uint8_t noise_mask;        // PERCUS           - FUZZ mask (only in MC1 PREFORM)

    // The current volume value output to the physical driver 
    // (ranging from 0 to 65,535, scaled to 0–255 for output)
    volatile uint16_t current_loudness; // LOUDNS ($AB8)    - Current output volume (CL:Current Loudness)

} PartState;

// Engine parameters
extern volatile PartState parts[9];                         // engine status
extern volatile uint32_t current_song_tick;                 // Total tick count from the beginning of the song
extern volatile uint32_t initial_song_millis;               // When did the performance of this song begin?

extern uint32_t calculate_paddle_tick(uint16_t paddle);     // calculate timer value(us) from paddle value
extern void start_engine(uint32_t tick_us);                 // initialize and start song play
extern void change_speed(uint32_t new_tick_us);             // change speed
extern bool part_mute(uint8_t part, MuteOption mute);       // mute or unmute selected part, returns true if any part is muted.
extern void pause_engine(bool dopause, bool mute_on_pause); // pause song play with or without mute
extern void pause_alt_engine();                             // pause song play alternatively
extern void stop_engine();                                  // terminate song play
extern bool engine_running();                               // check and returns engine status
extern uint32_t get_current_tempo();                        // returns latest tempo setting