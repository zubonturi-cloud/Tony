/*
 *   file_handler.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <ctype.h>
#include <string.h>
#include "pico/stdlib.h"
#include "ff.h"
#include "buffers.h"
#include "serial.h"
#include "display.h"
#include "tony_io.h"
#include "song_sanity.h"
#include "msc_callback.h"
#include "file_handler.h"

// ============================================================
//    SD Card File Level Handling
//    in Non-MSC Mode (Normal Operation)
// ============================================================

// Local
static FATFS fs;

//--------------------------------------------------
// SD Card Volume
//--------------------------------------------------
FRESULT mount_SD(){
    if (sd_owner() == SD_OWNER_MSC) {
        printd("Can not mount SD Card while MSC connection is active\n");
        return FR_DENIED;   // Mass Strage Class access is active now
    }
    // Mount the SD card
    FRESULT fr = f_mount(&fs, "0:", 1);
    if (fr != FR_OK) {
        printd("\nFAILED TO MOUNT SD CARD\n");
    } else {
        printd("\nSD CARD MOUNTED\n");
        set_sd_owner(SD_OWNER_FATFS); // Set the owner to FatFS after mounting
    }
    return fr;
}

void unmount_SD(){
    if (sd_owner() == SD_OWNER_FATFS) {
        f_mount(NULL, "0:", 1); // Unmount the SD card
        set_sd_owner(SD_OWNER_NONE); // Set the owner to none after unmounting
        printd("SD CARD UNMOUNTED FROM FATFS\n");
    }
}

//--------------------------------------------------
// File Loader and Player
//--------------------------------------------------

// Lyric Loader (.tlc)

bool load_lyric_file(const char *filepath) {
    char tlc_path[MAX_PATH_LEN];
    FIL fil;
    FRESULT fr;

    // Duplicate file path
    strncpy(tlc_path, filepath, MAX_PATH_LEN - 1);
    tlc_path[MAX_PATH_LEN - 1] = '\0';

    // Find the starting position of the extension ('.')
    char *dot = strrchr(tlc_path, '.');
    if (!dot) {
        // Append the extension to the end if it is missing.
        dot = tlc_path + strlen(tlc_path);
    }

    // Replace extension with .tlc (prevent MAX_PATH_LEN overflow)
    if ((dot - tlc_path) + 4 < MAX_PATH_LEN) {
        strcpy(dot, ".tlc");
    } else {
        return false;
    }

    // By default, FatFs attempts to open files while ignoring case when LFN is enabled
    fr = f_open(&fil, tlc_path, FA_READ);
    
    // Fallback for cases where opening with lowercase fails
    if (fr != FR_OK) {
        strcpy(dot, "TLC");
        fr = f_open(&fil, tlc_path, FA_READ);
    }

    if (fr != FR_OK) {
        // If the .tlc file does not exist, terminate successfully (no lyrics)
        return false;
    }

    // Clear lyric_buffer
    memset(lyric_buffer, 0, LYRIC_BUFFER_SIZE);

    // Check file size
    FSIZE_t file_size = f_size(&fil);
    if (file_size >= LYRIC_BUFFER_SIZE) {
        // - 1 to leave room for the null
        file_size = LYRIC_BUFFER_SIZE - 1;
    }

    UINT actual_size = 0;
    fr = f_read(&fil, lyric_buffer, (UINT)file_size, &actual_size);
    f_close(&fil);

    if (fr == FR_OK && actual_size > 0) {
        lyric_buffer[actual_size] = '\0'; // Ensure null-termination
        printd("Loaded lyric file: %s (%u bytes)\n", tlc_path, actual_size);
        return true;
    }
    return false;
}

// Song file Loader/Saver (.alf)


bool load_song_file(const char *ff_path) {
    FIL fil;
    FRESULT res = f_open(&fil, ff_path, FA_READ);
    if (res != FR_OK) {
        error_beep();
        printd("LOAD open error (%d): %s\n", (int)res, ff_path);
        return false;
    }

    FSIZE_t fsize = f_size(&fil);
    if (fsize > (FSIZE_t)SONG_BUFFER_SIZE) {
        printd("File too large (%lu bytes > max %u)\n",
               (unsigned long)fsize, (unsigned)SONG_BUFFER_SIZE);
        f_close(&fil);
        return false;
    }

    UINT br = 0;
    res = f_read(&fil, song_buffer, (UINT)fsize, &br);
    f_close(&fil);

    if (res != FR_OK || br != (UINT)fsize) {
        error_beep();
        printd("LOAD read error (%d, read %u/%lu)\n",
               (int)res, (unsigned)br, (unsigned long)fsize);
        return false;
    }
    set_song_stat_fileload(ff_path, (size_t)br);
    printd("Loaded %u bytes from %s\n", (unsigned)actual_song_size, ff_path);
    return true;
}

bool save_song_file(const char *ff_path, uint16_t size) {
    FIL fil;
    // Change FA_CREATE_ALWAYS to FA_CREATE_NEW to prevent overwriting
    FRESULT res = f_open(&fil, ff_path, FA_WRITE | FA_CREATE_ALWAYS); // Overwrites existing file
    if (res != FR_OK) {
        error_beep();
        printd("SAVE open error (%d): %s\n", (int)res, ff_path);
        return false;;
    }

    UINT bw = 0;
    res = f_write(&fil, song_buffer, (UINT)size, &bw);
    FRESULT sync_res = f_sync(&fil);
    FRESULT close_res = f_close(&fil);

    if (res != FR_OK || bw != (UINT)size) {
        error_beep();
        printd("SAVE write error (%d, wrote %u/%u)\n",
               (int)res, (unsigned)bw, (unsigned)size);
        return false;
    }

    if (sync_res != FR_OK || close_res != FR_OK) {
        error_beep();
        printd("SAVE sync/close error (%d, %d)\n", (int)sync_res, (int)close_res);
        return false;
    }

    printd("Saved %u bytes to %s\n", (unsigned)size, ff_path);
    return true;
}

// Song file patcher (used for saving user preffered speed seting within the song file)

bool patch_song_file(const char *filepath, size_t target_buffer_index, uint8_t new_dat) {
    FIL fil;
    FRESULT fr;
    FRESULT fr2;
    UINT bytes_written;

    // Open in read/write mode
    fr = f_open(&fil, filepath, FA_READ | FA_WRITE); // using only FA_WRITE carries the risk of the file being erased
    if (fr != FR_OK) {
        correct_song_data();    // check song data and correct if possible
        return false;
    }
    // seek and write
    fr = f_lseek(&fil, target_buffer_index);
    if (fr == FR_OK) {
        fr = f_write(&fil, &new_dat, 1, &bytes_written);
    }
    f_close(&fil);

    fr2 = load_song_file(filepath); // Reload the patched file for verify
    correct_song_data();            // re-check sanity
    return (fr == FR_OK && fr2 == FR_OK && bytes_written == 1);
}
