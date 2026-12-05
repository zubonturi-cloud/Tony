#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>

#define serial_cmd_buf_SIZE 80

typedef void (*command_handler_t)(const char *cmd, uint16_t len);

// ---------------------------------------------------------------
// TinyUSB CDC low-level I/O
// ---------------------------------------------------------------
// Call once after tusb_init() (registers CDC as the stdio driver so that
// printf/putchar/getchar_timeout_us also go through CDC)
extern void serial_init(void);

// Returns the byte (0..255), or PICO_ERROR_TIMEOUT (-1) on timeout.
// timeout_us = 0 : check once and return immediately.
// tud_task() is called internally while waiting.
extern int  serial_getchar_timeout_us(uint32_t timeout_us);

// Number of bytes waiting in the receive FIFO
extern int  serial_available(void);

// '\n' is sent as "\r\n"
extern void serial_putchar(char c);
// Sent as is (for XMODEM etc.)
extern void serial_putchar_raw(uint8_t c);
// Raw block output (no newline conversion)
extern void serial_write(const uint8_t *buf, uint32_t len);

extern int  serial_vprintf(const char *format, va_list args);
extern int  serial_printf(const char *format, ...) __attribute__((format(printf, 1, 2)));
extern void serial_flush(void);

// Serial Communication
extern void printd(const char *format, ...);
extern void check_command_input();
extern void set_command_handler(command_handler_t handler);
extern void clear_cmd_buf();
extern bool rx_xmodem_to_song_buffer();
extern bool rx_raw_binary_to_song_buffer();
extern bool rx_text_to_lyric_buffer();

// Sleep while keeping TinyUSB serviced
extern void sleep_while_tusb(uint16_t xms);
