#ifndef LAB12_SYS_H
#define LAB12_SYS_H

#define VGA_START    0x00200000u
#define VGA_MAXLINE  48
#define VGA_MAXCOL   70
#define VGA_SIZE     (VGA_MAXLINE * VGA_MAXCOL)

void putstr(const char *str);
void putch(char ch);
void putuint(unsigned int value);
void putint(int value);
void vga_init(void);
void vga_cursor_tick(void);
void vga_cursor_reset(void);
void vga_cursor_hide(void);

/* Redraw the active terminal input and place the cursor within it. */
void vga_input_begin(void);
void vga_input_update(const char *text, unsigned int length,
                      unsigned int cursor);
void vga_input_finish(void);

#endif
