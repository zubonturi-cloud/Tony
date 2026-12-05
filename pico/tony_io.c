/*
 *   tony_io.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "serial.h"
#ifdef TONY_MODEL_SANTA_ANA
#include "PSG_driver.h"
#endif
#include "display.h"
#include "tony.h"
#include "tony_io.h"

// Local
static ButtonCommand sw_pushed = BUTTON_NONE;   // push button sw status, NONE, NEXT, PAUSE, PREV, ENTER
static absolute_time_t press_start_time;        // Record the time the button was pressed
static bool hold_event_sent = false;            // Hold event sent flag

// Read buttons realtime
ButtonEvent read_button(){
    int16_t sw_volt = 0;

    // Voltage measurement
    adc_select_input(2);
    sw_volt += adc_read();
    sw_volt >>= 4;

    if (sw_volt < 28){          // No button
        sw_pushed = BUTTON_NONE;
        return BTN_EVENT_NONE;
    } else if (sw_volt < 81){   // NEXT buttton
        if (sw_pushed != BUTTON_NEXT){
            sw_pushed = BUTTON_NEXT;
            return BTN_EVENT_NEXT_PUSH;
        } else {
            return BTN_EVENT_NEXT_HOLD;
        }
    } else if (sw_volt < 140){  // PAUSE button
        if (sw_pushed != BUTTON_PAUSE){
            sw_pushed = BUTTON_PAUSE;
            return BTN_EVENT_PAUSE_PUSH;
        } else {
            return BTN_EVENT_PAUSE_HOLD;
        }
    } else if (sw_volt < 215){  // PREV button
        if(sw_pushed != BUTTON_PREV){
            sw_pushed = BUTTON_PREV; 
            return BTN_EVENT_PREV_PUSH;
        } else {
            return BTN_EVENT_PREV_HOLD;
        }
    } else {                    // ENTER button
        if (sw_pushed != BUTTON_ENTER){                  
            sw_pushed = BUTTON_ENTER;
            return BTN_EVENT_ENTER_PUSH;
        } else { // ENTER being held down
            return BTN_EVENT_ENTER_HOLD;    
        }
    }
}

// Get button event
ButtonEvent get_button_event(){
    int16_t sw_volt = 0;

    // Voltage measurement
    adc_select_input(2);
    sw_volt += adc_read();
    sw_volt >>= 4;

    // Determine the current button type
    ButtonCommand current_sw = BUTTON_NONE;
    ButtonEvent push_event = BTN_EVENT_NONE;
    ButtonEvent hold_event = BTN_EVENT_NONE;

    if (sw_volt < 28){          // No button
        sw_pushed = BUTTON_NONE;
        hold_event_sent = false;
        return BTN_EVENT_NONE;
    } else if (sw_volt < 81){   // NEXT button
        current_sw = BUTTON_NEXT;
        push_event = BTN_EVENT_NEXT_PUSH;
        hold_event = BTN_EVENT_NEXT_HOLD;
    } else if (sw_volt < 140){  // PAUSE button
        current_sw = BUTTON_PAUSE;
        push_event = BTN_EVENT_PAUSE_PUSH;
        hold_event = BTN_EVENT_PAUSE_HOLD;
    } else if (sw_volt < 215){  // PREV button
        current_sw = BUTTON_PREV;
        push_event = BTN_EVENT_PREV_PUSH;
        hold_event = BTN_EVENT_PREV_HOLD;
    } else {                    // ENTER button
        current_sw = BUTTON_ENTER;
        push_event = BTN_EVENT_ENTER_PUSH;
        hold_event = BTN_EVENT_ENTER_HOLD;
    }

    // If the button has changed since the previous check
    if (sw_pushed != current_sw) {
        sw_pushed = current_sw;
        press_start_time = get_absolute_time(); // Record the press start time
        hold_event_sent = false;                // Reset the hold flag
        return push_event;                      // Return a press event
    } 
    
    // If the same button is being held down
    else {
        // If a hold event has already been sent, do nothing
        if (hold_event_sent) {
            return BTN_EVENT_NONE;
        }

        // Check whether the specified duration (1 second) has elapsed since the press began (non-blocking)
        if (absolute_time_diff_us(press_start_time, get_absolute_time()) >= (BUTTON_HOLD_TIME_MS * 1000)) {
            hold_event_sent = true; // Set a flag to send the hold event only once
            return hold_event;
        }
    }

    return BTN_EVENT_NONE;
}

uint16_t read_pot(){
    uint16_t voltage = 0;
    adc_select_input(1);
    for (int i=0; i<=10; i++){
        sleep_while_tusb(5);               // keep USB alive while averaging
        voltage += adc_read();             // 0..40950
    }
    return voltage;
}

void init_analog(){
    // Pot and Buttons
    adc_init();
    adc_gpio_init(27);                      // speed setting pot
    adc_gpio_init(28);                      // push buttons
}

void init_led(){
    gpio_init(UNCAL_LED_PIN);
    gpio_set_dir(UNCAL_LED_PIN, GPIO_OUT);
    gpio_put(UNCAL_LED_PIN, false);         // OFF
}

static int64_t blinker_callback(alarm_id_t id, void *user_data) {
    gpio_put(UNCAL_LED_PIN, true);
    return 0; 
}

void blink_led(){
    gpio_put(UNCAL_LED_PIN, false);
    add_alarm_in_ms(400, blinker_callback, NULL, true);
}

void led_on(bool on){
    gpio_put(UNCAL_LED_PIN, on);
}

void appleII_beep(){
    debug_print_t saved_flag;
    saved_flag = debug_print;
    debug_print = DEBUG_PRINT_NONE;
    open_driver();
    set_pitch(1, 0, 0x7B);                  // Mid, Ch0 NOTE B5-1/4
    set_loudness(1, 0, 255, false);
    sleep_while_tusb(13);
    set_pitch(0, 0, 0x7B);                  // Left, Ch0 NOTE B5-1/4
    set_loudness(0, 0, 220, false);
    sleep_while_tusb(7);
    set_pitch(2, 0, 0x7B);                  // Right, Ch0 NOTE B5-1/4
    set_loudness(2, 0, 220, false);
    sleep_while_tusb(80);
    close_driver();
    debug_print = saved_flag;
}

void error_beep(){
    if (prompt_char == ']'){
        appleII_beep();
        printd("?");
    } else if (prompt_char == '>'){
        // No beep while DIRECT MODE
        tony_print("*** ");                 // only on screen
        printf("ERR: ");
    }    
}