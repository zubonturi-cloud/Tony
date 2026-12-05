#pragma once

extern uint16_t clamp_mon_addr(uint32_t addr);
extern char convert_tony_to_ascii(uint8_t c);
extern void dump_mon_range(uint16_t start, uint16_t end, bool wide);

extern void monitor_loop();
extern void parse_monitor_ctrlcmd(const char *cmd, uint16_t len);