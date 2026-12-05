#pragma once

#include "ff.h"

//extern char song_path[MAX_PATH_LEN]; 

extern FRESULT mount_SD();
extern void unmount_SD();

extern bool load_lyric_file(const char *filepath);
extern bool load_song_file(const char *filepath);
extern bool save_song_file(const char *filepath, uint16_t size);
extern bool patch_song_file(const char *filepath, size_t target_buffer_index, uint8_t new_value);