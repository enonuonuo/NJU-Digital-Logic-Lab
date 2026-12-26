#ifndef LAB12_GRAPHICS_H
#define LAB12_GRAPHICS_H

#define GFX_WIDTH   1024
#define GFX_HEIGHT  768
#define GFX_FRAME_BYTES 0x000c0000u

/* Four 768 KiB buffers occupy DDR offsets 8-11 MiB; background uses 12 MiB. */
#define GFX_DESKTOP_BUFFER0_OFFSET  0x00800000u
#define GFX_DESKTOP_BUFFER1_OFFSET  0x008c0000u
#define GFX_APP_BUFFER0_OFFSET      0x00980000u
#define GFX_APP_BUFFER1_OFFSET      0x00a40000u

#define DISPLAY_MODE_TEXT      0u
#define DISPLAY_MODE_GRAPHICS  1u

#define COLOR_BLACK       0x00
#define COLOR_WHITE       0xff
#define COLOR_DESKTOP     0x49
#define COLOR_STATUS      0x24
#define COLOR_CARD        0x25
#define COLOR_CARD_ACTIVE 0x6d
#define COLOR_BORDER      0x92
#define COLOR_SELECT      0xfe
#define COLOR_CYAN        0x1f
#define COLOR_YELLOW      0xfc
#define COLOR_GREEN       0x1c

void graphics_set_mode(unsigned int mode);
void graphics_use_buffer_pair(unsigned int front_offset,
                              unsigned int back_offset);
void graphics_get_buffer_pair(unsigned int *front_offset,
                              unsigned int *back_offset);
void graphics_show_front(void);
void graphics_present(void);
void graphics_present_no_sync(void);
void graphics_present_full(void);
void graphics_pixel(int x, int y, unsigned char color);
void graphics_fill(unsigned char color);
void graphics_rect(int x, int y, int width, int height, unsigned char color);
void graphics_draw_char(int x, int y, unsigned char ch,
                        unsigned char foreground, int background);
void graphics_draw_text(int x, int y, const char *text,
                        unsigned char foreground, int background);
void graphics_line(int x0, int y0, int x1, int y1, unsigned char color);
void graphics_circle(int center_x, int center_y, int radius,
                     unsigned char color);
void graphics_draw_rle(int x, int y, int width, int height,
                       const unsigned char *data, unsigned int size);
void graphics_draw_packbits(int x, int y, int width, int height,
                            const unsigned char *data, unsigned int size);
void graphics_draw_mono_x3(int x, int y, int width, int height,
                           const unsigned char *data,
                           unsigned char foreground, unsigned char background);

#endif
