#pragma once

#define LORES_BLACK     0x00
#define LORES_BLUE      0x02
#define LORES_YELLOW    0x0D
#define LORES_WHITE     0x0F

extern volatile bool show_advertise;        // announcement message protect flag
extern volatile bool soft_graytext;         // display in gray flag

extern void clear_text_screen();
extern void clear_mixed_screen(bool all_text);
extern void scroll_text_screen();
extern void tony_show_msg(uint8_t x, uint8_t y, const char *str);
extern void tony_show_dim_msg(uint8_t x, uint8_t y, const char *str, uint8_t bstart, uint8_t bend);
extern void put_lores_block(uint8_t x, uint8_t y, uint8_t color) ;

extern void tony_echo(const uint8_t c);
extern void tony_print(const char *str);
extern void show_cursor();
extern void hide_cursor();

extern void set_gray_attrib(uint8_t part, bool mute);
extern void avertise_message(const char *src, uint16_t duration, bool dim);

extern void init_note_display(uint8_t numpart);
extern void show_title(uint16_t title_offset);
extern void update_block_color(uint8_t part, uint8_t loudness);
extern void update_block_position(uint8_t part, uint16_t pitch);
