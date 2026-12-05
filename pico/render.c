/*
 * VGA display logic adapted from AppleII-VGA
 * Copyright (c) 2021-2023 Mark Aikens, David Kuder (MIT License)
 * Modified for this project.
 */

#include "render.h"
#include "buffers.h"


void render_init() {
    // Generating hires table was here
}


void render_loop() {
#ifdef RENDER_TEST_PATTERN
    while(1) {
        render_vga_testpattern();
    }
#else
    while(1) {
        update_text_flasher();

        switch(soft_switches & SOFTSW_MODE_MASK) {
        case 0:
            render_lores();
            break;
        case SOFTSW_MIX_MODE:
            render_mixed_lores();
            break;
      
        default:
            {
                render_text();
            }
            break;
        }
    }
#endif
}
