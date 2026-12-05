#pragma once

// Speed mode
typedef enum {
    SPEED_MODE_CAL = 0,
    SPEED_MODE_UNCAL,
    SPEED_MODE_DEL
} SpeedMode;

// Mute mode
typedef enum {
    MUTE_MODE_NONE = 0,
    MUTE_MODE_SOLO,
    MUTE_MODE_SEL
} MuteMode;

extern volatile uint16_t user_preferred_speed;      // User-set speed (16-bit paddle value set by potentiometer)  

extern uint16_t parse_song_file();
extern void init_player();
extern void player();
extern void parse_player_ctrlcmd(const char *buffer, uint16_t len);

extern void abort_play();
extern void abort_song();
extern void takeback_song();
