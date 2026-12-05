/*
 *   picker.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "pico/stdlib.h"
#include "ff.h"
#include "buffers.h"
#include "serial.h"
#include "player.h"
#include "display.h"
#include "file_handler.h"
#include "song_sanity.h"
#include "picker.h"

// Global
volatile PlayMode g_play_mode = PLAY_FINISHED;  // mode switch

// Local
static char line[MAX_PATH_LEN];         // Temporary buffer for playlist file reading
static uint16_t song_gap_ms = 2500;     // Gap length to place before the next song
static bool in_directory = false;       // Scanning song file in sub directory now

DIR subdir;                             // Current sub directory
FILINFO sdfno;                          //  and it's file number
FIL plist_fil;                          // Playlist file handle

// Ring buffer for History
#define HISTORY_SIZE    50                          // Maximum number of history entries
static char history[HISTORY_SIZE][MAX_PATH_LEN];    // Playback history buffer
static int history_head = 0;                        // The position to write to next in the history buffer
static int history_count = 0;                       // Number of currently stored history entries
static int history_cursor = -1;                     // Navigating back position by "PREV" button (-1=the most recent)
static char song_path[MAX_PATH_LEN] = "";           // Path to the single song file
static uint16_t history_gap[HISTORY_SIZE];          // Silence to insert *before* playing the track from the history slot


static void play_single_song(const char *filepath) {

    if (filepath[0] == '\0') return;

    printd("Playing: %s\n", filepath);
    if (load_song_file(filepath)) {
        correct_song_data();                        // check song data and correct if possible
        load_lyric_file(filepath);                  // Load the lyrics file (.tlc) when the music file loads successfully
        init_player();
        player();   // actual playback (g_play_mode will be updated by button interrupts inside)
    } else {
        printd("Failed to load song: %s\n", filepath);
    }
    printd("Return with PlayMode:%d\n", g_play_mode);
}

//--------------------------------------------------
// History Buffer Operations
//--------------------------------------------------

// Add a new playback history entry
static void push_history(const char *path, uint16_t gap_ms) {
    snprintf(history[history_head], MAX_PATH_LEN, "%.63s", path);
    history[history_head][MAX_PATH_LEN - 1] = '\0'; // save path
    history_gap[history_head] = gap_ms; // and gap before play
    history_head = (history_head + 1) % HISTORY_SIZE;
    if (history_count < HISTORY_SIZE) {
        history_count++;
    }
    // Reset the cursor to the latest (-1) during normal playback
    history_cursor = -1;
}

// "Previous": Go back one step to the past
static bool pop_prev_history() {
    // No history, or history contains only the current song, cannot go back any further
    if (history_count <= 1) {
        printd("No history record\n");
        avertise_message("NO HISTORY RECORDED", 1500, true);
        return false;
    }

    if (history_cursor == -1) { 
        // When PREV is pressed for the first time during normal playback:
        //  The currently playing song is at "history_head - 1"
        //  so the one immediately preceding it is at "history_head - 2"
        history_cursor = (history_head - 2 + HISTORY_SIZE) % HISTORY_SIZE;
    } else {    
        // When already navigating backwards using PREV: go back one more step
        int oldest_pos = (history_head - history_count + HISTORY_SIZE) % HISTORY_SIZE;
        
        // Check if the oldest history entry has already been reached
        if (history_cursor == oldest_pos) {
            printd("Reached oldest history!\n");
            avertise_message("NO MORE HISTORY", 1500, true);
            return false; // Can not go back any further
        }
        
        history_cursor = (history_cursor - 1 + HISTORY_SIZE) % HISTORY_SIZE;
    }

    strncpy(song_path, history[history_cursor], MAX_PATH_LEN - 1);
    song_path[MAX_PATH_LEN - 1] = '\0'; 
    song_gap_ms = history_gap[history_cursor];
    return true;
}

// "Next": Move one step forward (toward the latest) in the history
static bool pop_next_history() {
    if (history_cursor == -1) return false; // It's not even in the history

    int latest_pos = (history_head - 1 + HISTORY_SIZE) % HISTORY_SIZE;
    if (history_cursor == latest_pos) {
        // Already caught up to the latest, so returning to normal playback mode
        history_cursor = -1;
        return false; 
    }

    // One step into the future
    history_cursor = (history_cursor + 1) % HISTORY_SIZE;
    strncpy(song_path, history[history_cursor], MAX_PATH_LEN - 1);
    song_path[MAX_PATH_LEN - 1] = '\0';
    song_gap_ms = history_gap[history_cursor];
    return true;
}

//--------------------------------------------------
// Directory & Playlist Operations
//--------------------------------------------------

static void reset_playlist(){
    if (in_directory) {     // Close the subdirectory if it is open
        f_closedir(&subdir);
    }
    f_lseek(&plist_fil, 0); // Rewind the playlist to the beginning
    in_directory = false;
}

static bool is_supported_audio_file(const char *filename) {
    const char *ext = strrchr(filename, '.');
    if (!ext) return false;

    char ext_lower[16] = {0};
    for (int i = 0; ext[i] && i < 15; i++) {
        ext_lower[i] = (char)tolower((unsigned char)ext[i]);
    }
   
    return ((strcmp(ext_lower, ".alf") == 0) || (strcmp(ext_lower, ".ton") == 0));
}

// Detect and execute commands in the playlist
static bool parse_directive(const char *line) {
    // Skip leading space
    while (*line == ' ' || *line == '\t') line++;

    // Commands must start with '#'
    if (*line != '#') return false;

    // #SONG_GAP=nnnn ?
    if (strncmp(line, "#SONG_GAP=", 10) == 0) {
        unsigned int ms;
        if (sscanf(line + 10, "%u", &ms) == 1) {
            song_gap_ms = ms;
            printd("SONG_GAP=%u command detected in playlist\n", ms);
            return true;
        }
    } 
    // #END ?
    else if (strcmp(line, "#END") == 0) {
        g_play_mode = PLAY_STOP;
        printd("END command detected in playlist\n");
        return true;
    }
    // #LOOP ?
    else if (strcmp(line, "#LOOP") == 0) {
        g_play_mode = PLAY_REPEAT_ALL;
        reset_playlist();
        printd("LOOP command detected in playlist\n");
        return true;
    }    
    printd("Unknown directive in playlist: %s\n", line);
    return true;
}

static bool enter_directory(const char* dir_path) {
    FRESULT fr = f_opendir(&subdir, dir_path);
    if (fr != FR_OK) return false;
    in_directory = true;
    printd("Entering directory: %s\n", dir_path);
    return true;
}

static bool get_path_from_directory(const char* dir_path) {
    FRESULT fr;

    if (!in_directory) {
        if (!enter_directory(dir_path)) {
            printd("Warning: Can not enter directory %s\n", dir_path);
            return false;
        }
    }

    while (1) { 
        fr = f_readdir(&subdir, &sdfno);
        if (fr != FR_OK || sdfno.fname[0] == 0) { // Error or end of directory
            f_closedir(&subdir);
            in_directory = false;
            printd("Exit directory\n");
            return false;
        }    

        if (!(sdfno.fattrib & AM_DIR)) { 
            if (is_supported_audio_file(sdfno.fname)){
                
                if (strlen(dir_path) + 1 + strlen(sdfno.fname) + 1 >= MAX_PATH_LEN) {
                    printd("Warning: Path too long, skipped\n");
                    continue;
                }
                // snprintf(song_path, MAX_PATH_LEN, "%s/%s", dir_path, sdfno.fname);
                song_path[0] = '\0'; // Using strncat solely to satisfy GCC
                strncat(song_path, dir_path, MAX_PATH_LEN - 1); 
                strncat(song_path, "/", MAX_PATH_LEN - strlen(song_path) - 1);
                strncat(song_path, sdfno.fname, MAX_PATH_LEN - strlen(song_path) - 1);
                return true; // Song found
            }
        }
    }
}

// Get the next song from the playlist (or folder) into `song_path`
static bool get_path_from_playlist() {
    // 1. If already exploring the directory, retrieve the next song from it
    if (in_directory) {
        if (get_path_from_directory(line)) {
            printd("Exploring the directory and found one\n");
            return true;
        }
        // Proceeds to the next line when finished directory
    }

    // 2. Read the next line (file or folder) from playlist.txt
    printd("Checking tracks in the playlist\n");
    while (f_gets(line, sizeof(line), &plist_fil)) {
        // Remove line break
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '\0') continue;      // skip empty line

        if (parse_directive(line)) {        // parse if commands in the playlist
            // Check early end of playlist by command
            if (g_play_mode == PLAY_REPEAT_ALL){
                printd("Early end of playlist by LOOP\n");
                continue;
            }
            if (g_play_mode == PLAY_STOP){
                printd("Early end of playlist by END\n");
                return false;
            }
            continue;                       // go next line of the playlist
        }

        FILINFO fno;
        if (f_stat(line, &fno) == FR_OK) {
            if (fno.fattrib & AM_DIR) {
                // Folders: Enter and retrieve the first song
                if (get_path_from_directory(line)) {
                    printd("Assigned next directory to play\n");
                    return true;
                }
            } else {
                if (is_supported_audio_file(line)) {
                    strncpy(song_path, line, MAX_PATH_LEN - 1);
                    song_path[MAX_PATH_LEN - 1] = '\0';
                    printd("Found the next track\n");
                    return true;
                } else {
                    printd("Skipped unsupported file in playlist: %s\n", line);
                }
            }
        }
    }

    // Reached the end of the playlist
    printd("No track found\n");
    return false;
}

//--------------------------------------------------
// Song Selection Logic
//--------------------------------------------------

static void go_next_song() {
    // Navigating back through the history
    if (history_cursor != -1) {
        if (pop_next_history()) {
            printd("Forward in history: %s\n", song_path);
            return;
        }
        // If the process catches up to the latest history, 
        // proceeds the standard retrieval below
        printd("Reached latest history, switching to playlist.\n");
    }

    // Standard playback (retrieved from the playlist)
    printd("Picking from playlist\n");
    if (!get_path_from_playlist()) { // When the end of the playlist is reached
        if (g_play_mode == PLAY_REPEAT_ALL) {
            printd("Playlist end. Rewinding playlist...\n");
            reset_playlist();
            if (!get_path_from_playlist()) {
                g_play_mode = PLAY_STOP;
                return;
            }
        } else {
            // Stop if no repeat
            g_play_mode = PLAY_STOP;
            return;
        }
    }

    // Add to history if the new song was successfully retrieved
    push_history(song_path, song_gap_ms);
}

static void go_prev_song() {
    // Get the previous song from the history
    printd("Picking track from history cursor %d\n", history_cursor);
    if (!pop_prev_history()) {
        printd("Cannot go previous anymore.\n");
        if (g_play_mode == PLAY_PREV){
            g_play_mode = PLAY_SAME;    // Do not try to go further
        }
    }
}
//--------------------------------------------------
// Main Picker Loop
//--------------------------------------------------

void picker_loop() {
    if (f_open(&plist_fil, "playlist.txt", FA_READ) != FR_OK) {
        tony_print("\n");
        tony_print("CAN NOT OPEN PLAYLIST.TXT\n");
        printd("Error: Cannot open playlist.txt\n");
        return;
    }
    clear_mixed_screen(true);
    printd("Reading playlist.txt\n");
    g_play_mode = PLAY_FINISHED; // Initial state: Advance to the first song

    while ((g_play_mode != PLAY_STOP) && (g_play_mode != PLAY_ABORT)) {
        switch (g_play_mode) {
            case PLAY_FINISHED:
            case PLAY_REPEAT_ALL:
                go_next_song();
                sleep_ms(song_gap_ms);
                printd("Makeing gap between songs %dms\n", song_gap_ms);
                if (g_play_mode != PLAY_STOP){
                    play_single_song(song_path);    // load and play
                }
                break;

            case PLAY_NEXT:
                go_next_song();
                if (g_play_mode != PLAY_STOP){
                    play_single_song(song_path);    // load and play
                }    
                break;

            case PLAY_REPEAT_TRACK:
                sleep_ms(song_gap_ms);
                printd("Makeing gap between songs %dms\n", song_gap_ms);
                init_player();
                player();               // play without loading file
                break;

            case PLAY_SAME:
                init_player();
                player();               // play without loading file
                break;

            case PLAY_PREV:
                go_prev_song();
                play_single_song(song_path);        // load and play
                break;

            default:
                printd("Unknown PlayMode detected\n");
                g_play_mode = PLAY_ABORT;
                break;
        }
    }

    if (in_directory) f_closedir(&subdir);
    f_close(&plist_fil);
    tony_print("\n");
    if (g_play_mode == PLAY_STOP){
        tony_print("END OF PLAYLIST\n");
        printd("Playback playlist.txt has finished\n");
    }
}