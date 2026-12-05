#pragma once

/*
 * Karaoke lyric display driver for Tony.
 *
 * Usage:
 *   tony_karaoke_init();              // once, when playback starts
 *   while (playing) {
 *       ...
 *       tony_karaoke_update();        // once per main loop iteration
 *   }
 *   tony_karaoke_cleanup();           // once, when playback ends
 *
 */

void tony_karaoke_init(void);
bool tony_karaoke_update(void);         // Is there more tick tag waiting?
void tony_karaoke_cleanup(void);

