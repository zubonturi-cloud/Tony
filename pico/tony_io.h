#pragma once


#define UNCAL_LED_PIN 26            // -> 74HCT244 pin2  -> 74HCT244 pin18
#define BUTTON_HOLD_TIME_MS 1000    // used only for unblocking timer count compare mode

// Button command
typedef enum {
    BUTTON_NONE = 0,
    BUTTON_NEXT,
    BUTTON_PAUSE,
    BUTTON_PREV,
    BUTTON_ENTER
} ButtonCommand;

// Button event
typedef enum {
    BTN_EVENT_NONE = 0,
    BTN_EVENT_NEXT_PUSH,
    BTN_EVENT_PAUSE_PUSH,
    BTN_EVENT_PREV_PUSH,
    BTN_EVENT_ENTER_PUSH,
    BTN_EVENT_NEXT_HOLD,
    BTN_EVENT_PAUSE_HOLD,
    BTN_EVENT_PREV_HOLD,
    BTN_EVENT_ENTER_HOLD
} ButtonEvent;

extern ButtonEvent read_button();
extern ButtonEvent get_button_event();
extern uint16_t read_pot();
extern void init_analog();
extern void init_led();
extern void blink_led();
extern void led_on(bool on);
extern void appleII_beep();
extern void error_beep();