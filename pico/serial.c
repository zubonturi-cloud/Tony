/*
 *   serial.c
 *   Copyright (c) 2026 Masato Negishi (MIT License)
 */

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/stdio/driver.h"
#include "pico/error.h"
#include "tusb.h"
#include "buffers.h"
#include "display.h"
#include "song_sanity.h"
#include "tony.h"
#include "serial.h"

/*

    Serial Communication (TinyUSB CDC) with buffer

    Reading Potentiometers and Buttons

    -------------------------------------------------
    Do not use getchar_timeout_us(timeout) via stdio, 
    as it does not function correctly.
    Input operations that involve waiting should be 
    replaced with "serial_getchar_timeout_us()".
    -------------------------------------------------
*/

// XMODEM Receiver
#define XMODEM_SOH 0x01
#define XMODEM_ETX 0x03
#define XMODEM_EOT 0x04
#define XMODEM_ACK 0x06
#define XMODEM_NAK 0x15
#define XMODEM_CAN 0x18

// Binary Receiver
#define RAW_RX_TIMEOUT_US  1000000 

// Text Receiver
#define CONTROL_Z  '\26'
#define TEXT_RX_TIMEOUT_US  1000000

// CDC transmit: give up (drop data) if the host does not drain the FIFO for this long
#define CDC_WRITE_TIMEOUT_MS  100

// Local
static char serial_cmd_buf[serial_cmd_buf_SIZE] = "";
static uint8_t serial_cmd_pos = 0;
static command_handler_t current_handler = NULL;

//-------------------------------------------------------------------------------------------
// TinyUSB CDC low-level I/O
//
// NOTE: Do NOT call these from inside TinyUSB callbacks (tud_msc_*_cb etc.).
//       They call tud_task() internally and would re-enter the USB stack.
//-------------------------------------------------------------------------------------------

int serial_available(void) {
    return (int) tud_cdc_available();
}

int serial_getchar_timeout_us(uint32_t timeout_us) {
    absolute_time_t until = make_timeout_time_us(timeout_us);
    do {
        tud_task();
        if (tud_cdc_available()) {
            uint8_t c;
            if (tud_cdc_read(&c, 1) == 1) return c;
        }
    } while (!time_reached(until));
    return PICO_ERROR_TIMEOUT;
}

// Write a block to the CDC. Blocks (while running tud_task) when the FIFO is full.
// If no terminal is connected (DTR low) or the host stalls, the data is dropped
// so that the program never hangs because nobody is listening.
void serial_write(const uint8_t *buf, uint32_t len) {
    if (len == 0) return;

    absolute_time_t deadline = make_timeout_time_ms(CDC_WRITE_TIMEOUT_MS);
    while (len > 0) {
        if (!tud_cdc_connected()) return;           // nobody listening

        uint32_t n = tud_cdc_write(buf, len);
        if (n > 0) {
            buf += n;
            len -= n;
            deadline = make_timeout_time_ms(CDC_WRITE_TIMEOUT_MS);
        }
        if (len > 0) {                              // FIFO full: let USB drain it
            tud_cdc_write_flush();
            tud_task();
            if (time_reached(deadline)) return;     // host not reading: drop
        }
    }
    tud_cdc_write_flush();
    tud_task();
}

void serial_putchar_raw(uint8_t c) {
    serial_write(&c, 1);
}

void serial_putchar(char c) {
    if (c == '\n') {
        const uint8_t crlf[2] = { '\r', '\n' };
        serial_write(crlf, 2);
    } else {
        serial_write((const uint8_t *)&c, 1);
    }
}

void serial_flush(void) {
    tud_cdc_write_flush();
    tud_task();
}

// Output text, converting "\n" to "\r\n"
static void serial_write_text(const char *s, uint32_t len) {
    uint32_t start = 0;
    for (uint32_t i = 0; i < len; i++) {
        if (s[i] == '\n') {
            if (i > start) serial_write((const uint8_t *)s + start, i - start);
            serial_write((const uint8_t *)"\r\n", 2);
            start = i + 1;
        }
    }
    if (len > start) serial_write((const uint8_t *)s + start, len - start);
}

int serial_vprintf(const char *format, va_list args) {
    static char buf[256];                           // not re-entrant (single caller context only)
    int n = vsnprintf(buf, sizeof(buf), format, args);
    if (n < 0) return n;
    uint32_t len = ((uint32_t)n < sizeof(buf)) ? (uint32_t)n : (uint32_t)sizeof(buf) - 1;
    serial_write_text(buf, len);
    return n;
}

int serial_printf(const char *format, ...) {
    va_list args;
    va_start(args, format);
    int n = serial_vprintf(format, args);
    va_end(args);
    return n;
}

//-------------------------------------------------------------------------------------------
// Register CDC as a stdio driver so that printf / putchar / getchar_timeout_us work again
//-------------------------------------------------------------------------------------------

static void cdc_stdio_out_chars(const char *buf, int len) {
    // CRLF conversion is done by the stdio layer (crlf_enabled below)
    serial_write((const uint8_t *)buf, (uint32_t)len);
}

static void cdc_stdio_out_flush(void) {
    serial_flush();
}

static int cdc_stdio_in_chars(char *buf, int len) {
//  tud_task(); <<This may cause PANIC issue. Do not call tud_task() here. Instead, call tud_task() in the main loop. 
    if (!tud_cdc_available()) return PICO_ERROR_NO_DATA;
    return (int) tud_cdc_read(buf, (uint32_t)len);
}

static stdio_driver_t cdc_stdio_driver = {
    .out_chars = cdc_stdio_out_chars,
    .out_flush = cdc_stdio_out_flush,
    .in_chars  = cdc_stdio_in_chars,
#if PICO_STDIO_ENABLE_CRLF_SUPPORT
    .crlf_enabled = true,
#endif
};

// Call after tusb_init()
void serial_init(void) {
    stdio_set_driver_enabled(&cdc_stdio_driver, true);
}

//-------------------------------------------------------------------------------------------

// clear command buffer
void clear_cmd_buf(){
    serial_cmd_buf[0] = '\x0';
    serial_cmd_pos = 0;        
}

// custom debug output
void printd(const char *format, ...)
{
    if (debug_print == DEBUG_PRINT_NONE) return;

    tud_task();
    char buf[256];  // not re-entrant (single caller context only)

    va_list args;
    va_start(args, format);
    int n = vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);

    if (n < 0) return;

    if (debug_print == DEBUG_PRINT_SERIAL ||
        debug_print == DEBUG_PRINT_ALL) {
        serial_write_text(buf, strlen(buf));
    }

    if (debug_print == DEBUG_PRINT_SCREEN ||
        debug_print == DEBUG_PRINT_ALL) {
        tony_print(buf);
    }
}

// Select serial command handler
void set_command_handler(command_handler_t handler) {
    current_handler = handler;
    clear_cmd_buf();
}

void check_command_input() {
    // Timeout 0 µs = If there is no input, 
    // return PICO_ERROR_TIMEOUT (-1) without waiting
    int c = serial_getchar_timeout_us(0);

    while (c != PICO_ERROR_TIMEOUT) {
        char ch = (char)c;

        // The command is checked on newline
        if (ch == '\r' || ch == '\n') { 
            printd("\n");
            serial_cmd_buf[serial_cmd_pos] = '\0';  // Null termination
            if (current_handler != NULL) {          // jump to the handler
                current_handler(serial_cmd_buf, serial_cmd_pos);
            }
            serial_cmd_pos = 0;                     // Reset the buffer to be sure
        }
        // Back Space
        else if (ch == '\b' || ch == 127) {
            if (serial_cmd_pos == 0) {
                serial_write((const uint8_t *)"\n", 1);
            } else {
                serial_cmd_pos--;
                if (command_echo) { 
                    serial_write((const uint8_t *)"\b \b", 3);  // Send via serial
                }
            }
            tony_echo(ch);
        }
        // Other Control Code
        else if (ch < '\x20') {
            if (ch == 0x03 || ch == 0x05) {
                serial_cmd_buf[0] = ch;
                serial_cmd_buf[1] = '\0';
                if (current_handler != NULL) {
                    // The handler should perform the check using `(uint8_t)cmd[0] < 0x20`
                    current_handler(serial_cmd_buf, 1);
                }
                serial_cmd_pos = 0;
            }
            // ** Add control codes that require immediate response here
        }
        // Normal text input
        else if (serial_cmd_pos < serial_cmd_buf_SIZE - 1) {
            if ((ch >= 'a') && (ch <= 'z')) { ch-= 0x20; };
            serial_cmd_buf[serial_cmd_pos++] = ch;
            if (command_echo) { serial_putchar(ch); } // Echo back
            tony_echo(ch);
        }

        // Read out the next queued characters all at once
        c = serial_getchar_timeout_us(0);
    }
}

// Receive song data in XMODEM
bool rx_xmodem_to_song_buffer() {
    printd("Waiting for XMODEM transmission...\n");
    
    uint16_t buf_idx = 0;
    uint8_t packet_num = 1;
    
    // Send a NAK to initiate the transfer.
    serial_putchar_raw(XMODEM_NAK);

    while (1) {
        int c = serial_getchar_timeout_us(1000000); // 1sec timeout
        if (c == PICO_ERROR_TIMEOUT) {
            serial_putchar_raw(XMODEM_NAK);
            continue;
        }

        if (c == XMODEM_ETX || c == XMODEM_CAN){
            printd("\nTransfer Aborted by user\n");
            return false;
        }

        if (c == XMODEM_EOT) { // End of Transfer
            serial_putchar_raw(XMODEM_ACK);
            set_song_stat_swapped(buf_idx);
            printd("\nTransfer Complete. Size: %d bytes\n", buf_idx);
            return true;
        }

        if (c == XMODEM_SOH) { // Start of packet 
            uint8_t blk = serial_getchar_timeout_us(1000000); (void) blk; // unused
            uint8_t blk_inv = serial_getchar_timeout_us(1000000); (void) blk_inv; // unused
            
            // Receive 128 bytes
            uint8_t pkt_data[128];
            for (int i = 0; i < 128; i++) {
                pkt_data[i] = serial_getchar_timeout_us(1000000);
            }
            uint8_t chksum = serial_getchar_timeout_us(1000000); (void) chksum; // unused

            // Copy to buffer
            for (int i = 0; i < 128; i++) {
                if (buf_idx < SONG_BUFFER_SIZE) {
                    song_buffer[buf_idx++] = pkt_data[i];
                }
            }

            packet_num++;
            serial_putchar_raw(XMODEM_ACK); // Send an ACK and proceed
        }
    }
}

// Receive song data in raw binary
bool rx_raw_binary_to_song_buffer() {
    printd("Ready for Raw Binary... Send data now.\n");
    
    uint16_t buf_idx = 0;

    // Wait just 5 seconds for the first byte to arrive
    int c;
    for (int i = 0; i < 50; i++){
        c = serial_getchar_timeout_us(100000); // Check at 100ms intervals
        if (c != PICO_ERROR_TIMEOUT) {
            // Received the first byte
            song_buffer[buf_idx++] = (uint8_t)c;
            break;
        }
    }

    // Continuous reception from the second byte onwards
    while (buf_idx < SONG_BUFFER_SIZE) {
        c = serial_getchar_timeout_us(RAW_RX_TIMEOUT_US);
        
        if (c == PICO_ERROR_TIMEOUT) {
            // terminates if data is interrupted for 1 second
            break;
        }

        song_buffer[buf_idx++] = (uint8_t)c;
    }

    set_song_stat_swapped(buf_idx);
    printd("\nRaw RX Complete. Received: %d bytes\n", buf_idx);

    return true;
}

// Receive karaoke data in raw binary
bool rx_text_to_lyric_buffer() {
    printd("Ready for tagged text... Send data now.\n");
    
    uint16_t buf_idx = 0;

    // Wait just 30 seconds for the first byte to arrive
    int c;
    for (int i = 0; i < 300; i++){
        c = serial_getchar_timeout_us(100000); // Check at 100ms intervals
        if (c != PICO_ERROR_TIMEOUT) {
            // Received the first byte
            lyric_buffer[buf_idx++] = (uint8_t)c;
            break;
        }
    }
    if (buf_idx == 0){
        lyric_buffer[0] = '\0';
        return false;
    }

    // Continuous reception from the second byte onwards
    while (buf_idx < LYRIC_BUFFER_SIZE - 1) {
        c = serial_getchar_timeout_us(TEXT_RX_TIMEOUT_US);
        
        if (c == PICO_ERROR_TIMEOUT) {
            // terminates if data is interrupted for 1 second
            break;
        }
        if ((char)c != CONTROL_Z){
            lyric_buffer[buf_idx++] = (char)c;
        } else {
            break;
        }
    }
    lyric_buffer[buf_idx]='\0'; 
    printd("\nText RX Complete. Received: %d bytes\n", buf_idx);
    return true;
}

// TinyUSB task: wait xms milliseconds while keeping USB serviced
void sleep_while_tusb(uint16_t xms){
    absolute_time_t until = make_timeout_time_ms(xms);
    do {
        tud_task();
    } while (!time_reached(until));
}
