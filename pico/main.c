/*
 * Based on code from AppleII-VGA (https://github.com/markadev/AppleII-VGA)
 * Copyright (c) 2021-2023 Mark Aikens, David Kuder (MIT License)
 * Modified for this project.
 *
 */

#include <pico/stdlib.h>
#include <pico/multicore.h>
#include <hardware/clocks.h>
#include "tony.h"
#include "board_config.h"
#include "config.h"
#include "render.h"
#include "vga.h"


static void core1_main() {
    vga_init();
    render_init();
    render_loop();
}

int main() {
    // Adjust system clock for better dividing into other clocks
    set_sys_clock_khz(CONFIG_SYSCLOCK * 1000, true);    // see board_config.h

    // Setup the on-board LED for debugging
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);

    config_load_defaults();     // Always default

    multicore_launch_core1(core1_main);

    tony_init();
    tony_loop();
}
