#pragma once

#include <stdint.h>

// TEC commands
// *** Signature 0 is reserved and cannot be used by anyone ***
#define TEC_SIGNATURE 38910         // TEC Signature for this driver

extern void open_driver();
extern void mute_all(bool mute);
extern void set_pitch(uint8_t pan, uint8_t channel, uint8_t pitch);
extern void set_loudness(uint8_t pan, uint8_t channel, uint8_t loudness, uint8_t noise);
extern int tec_command(uint8_t pan, uint8_t channel, uint8_t cmd, uint16_t param);
extern void close_driver();