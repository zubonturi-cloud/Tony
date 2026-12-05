#pragma once

typedef enum {
    SONG_STAT_UNDEFINED = 0,    // Befor loading
    SONG_STAT_FILELOAD,         // File loaded
    SONG_STAT_CHECKED,          // Checked and repaired
    SONG_STAT_EDITED,           // Edited by user
    SONG_STAT_SWAPPED,          // Data swapped
    SONG_STAT_NONFILE,          // Song without file
} Songstatus;

extern Songstatus song_status;

extern void set_song_stat_undefined();
extern void set_song_stat_fileload(const char *path, size_t size);
extern void set_song_stat_edited(size_t size);
extern void set_song_stat_swapped(size_t size);
extern void set_song_stat_nonfile(uint8_t parts, size_t size);

extern uint16_t patch_target();
extern void error_printd();
extern void correct_song_data();
