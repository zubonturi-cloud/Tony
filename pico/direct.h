#pragma once

#define C8_EM_DISABLE   0x80   // Envelope modification disable flag and
#define C8_GAP_FLAG     0x40   // Envelope setting command execution history bits
#define C8_ATTACK_FLAG  0x20
#define C8_RELEASE_FLAG 0x10
#define C8_DECAY_FLAG   0x08
#define C8_VOLUME_FLAG  0x04
#define C8_SUSTAIN_FLAG 0x02

extern volatile bool direct_mode;           // direct engine access (internal generated music data) mode flag
extern volatile int8_t infinite_note[9];    // infinite duration note flag for direct access mode, 0=end of note or rest 

extern void direct_loop();
extern void parse_direct_ctrlcmd(const char *cmd, uint16_t len);
