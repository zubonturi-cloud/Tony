#pragma once

// Play mode
typedef enum {
    PLAY_FINISHED = 0,  // Normal end of play, go next song
    PLAY_NEXT,          // Skip to next song
    PLAY_SAME,          // Repeat this song form the begining immediately
    PLAY_PREV,          // Skip to previous song
    PLAY_REPEAT_TRACK,  // Repeat same track after normal end of play
    PLAY_REPEAT_ALL,    // Repeat playlist when reached to end of the list
    PLAY_STOP,          // Finish playing
    PLAY_ABORT          // User interrupt
} PlayMode;

extern volatile PlayMode g_play_mode;       // Player play mode in player.c

extern void picker_loop();