#include "ui_theme.h"
#include "graphics.h"

static unsigned int text_width(const char *text)
{
    unsigned int length = 0u;
    while (text != 0 && text[length] != '\0')
        length++;
    return length * 9u;
}

void ui_draw_header(const char *title, const char *subtitle,
                    unsigned char accent)
{
    (void)subtitle;
    graphics_fill(UI_COLOR_BG);
    graphics_rect(0, 50, GFX_WIDTH, 2, accent);
    graphics_draw_text(28, 16, title, UI_COLOR_TEXT, -1);
}

void ui_draw_footer(const char *left, const char *right)
{
    unsigned int width = text_width(right);

    graphics_rect(0, 716, GFX_WIDTH, 52, UI_COLOR_PANEL);
    graphics_rect(0, 716, GFX_WIDTH, 2, UI_COLOR_BORDER);
    graphics_draw_text(28, 734, left, UI_COLOR_MUTED, -1);
    if (right != 0 && width < GFX_WIDTH / 2u)
        graphics_draw_text(GFX_WIDTH - 28 - (int)width, 734, right,
                           UI_COLOR_ACCENT, -1);
}

void ui_draw_panel(int x, int y, int width, int height,
                   unsigned char accent)
{
    (void)accent;
    graphics_rect(x, y, width, height, UI_COLOR_PANEL);
    graphics_rect(x, y, width, 1, UI_COLOR_BORDER);
    graphics_rect(x, y + height - 1, width, 1, UI_COLOR_BORDER);
}

void ui_draw_tag(int x, int y, const char *text, unsigned char color)
{
    int width = (int)text_width(text) + 16;

    graphics_rect(x, y, width, 24, UI_COLOR_PANEL_ALT);
    graphics_rect(x, y, 3, 24, color);
    graphics_draw_text(x + 8, y + 4, text, color, -1);
}

void ui_draw_unsigned(int x, int y, unsigned int value,
                      unsigned char color)
{
    char digits[10];
    unsigned int count = 0u;

    if (value == 0u) {
        graphics_draw_char(x, y, '0', color, -1);
        return;
    }
    while (value != 0u) {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    }
    while (count != 0u) {
        count--;
        graphics_draw_char(x, y, (unsigned char)digits[count], color, -1);
        x += 9;
    }
}
