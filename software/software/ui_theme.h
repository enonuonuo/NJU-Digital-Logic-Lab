#ifndef LAB12_UI_THEME_H
#define LAB12_UI_THEME_H

/* Light monochrome RGB332 palette: white surfaces, dark lines and text. */
#define UI_COLOR_BG          0xff
#define UI_COLOR_PANEL       0xdb
#define UI_COLOR_PANEL_ALT   0xb6
#define UI_COLOR_BORDER      0x92
#define UI_COLOR_TEXT        0x00
#define UI_COLOR_MUTED       0x49
#define UI_COLOR_ACCENT      0x00
#define UI_COLOR_SELECT      0x00
#define UI_COLOR_GREEN       0x00
#define UI_COLOR_YELLOW      0x49
#define UI_COLOR_RED         0x00
#define UI_COLOR_PURPLE      0x49
#define UI_COLOR_ORANGE      0x49

void ui_draw_header(const char *title, const char *subtitle,
                    unsigned char accent);
void ui_draw_footer(const char *left, const char *right);
void ui_draw_panel(int x, int y, int width, int height,
                   unsigned char accent);
void ui_draw_tag(int x, int y, const char *text, unsigned char color);
void ui_draw_unsigned(int x, int y, unsigned int value,
                      unsigned char color);

#endif
