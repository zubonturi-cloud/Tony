#pragma once

typedef enum { DEBUG_PRINT_NONE, DEBUG_PRINT_SERIAL, DEBUG_PRINT_SCREEN, DEBUG_PRINT_ALL } debug_print_t;

#define WHO_AM_I "Tony,Santa Ana,1.0\n"

extern debug_print_t debug_print;

extern volatile bool command_echo;          // need to echo back on the screen or not (switch for apple2_putc function) 
extern volatile char prompt_char;           // Simulated AppleII prompt char

extern char convert_tony_to_ascii(uint8_t c);
extern void parse_tony_ctrlcmd(const char *cmd, uint16_t len);
extern void tony_init();
extern void tony_loop();
