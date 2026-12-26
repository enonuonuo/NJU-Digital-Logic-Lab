#include "sys.h"
#include "timer.h"

#define CURSOR_BLINK_PERIOD_MS 500u

static volatile unsigned char *const vga_start =
    (volatile unsigned char *)VGA_START;

static int vga_line;
static int vga_ch;
static int cursor_visible;
static unsigned char cursor_saved_char;
static unsigned int cursor_last_toggle;

static int input_active;
static int input_start_line;
static int input_start_ch;
static unsigned int input_drawn_length;

static void vga_scroll_up(void)
{
    int row;
    int col;

    for (row = 0; row < VGA_MAXLINE - 1; row++) {
        for (col = 0; col < VGA_MAXCOL; col++) {
            vga_start[row * VGA_MAXCOL + col] =
                vga_start[(row + 1) * VGA_MAXCOL + col];
        }
    }

    for (col = 0; col < VGA_MAXCOL; col++)
        vga_start[(VGA_MAXLINE - 1) * VGA_MAXCOL + col] = 0;

    if (input_active && input_start_line > 0)
        input_start_line--;
}

static void vga_newline(void)
{
    vga_ch = 0;

    if (vga_line == VGA_MAXLINE - 1)
        vga_scroll_up();
    else
        vga_line++;
}

void vga_init(void)
{
    int index;

    vga_line = 0;
    vga_ch = 0;
    cursor_visible = 0;
    cursor_saved_char = 0;
    cursor_last_toggle = timer_read_ms();
    input_active = 0;
    input_start_line = 0;
    input_start_ch = 0;
    input_drawn_length = 0u;

    for (index = 0; index < VGA_SIZE; index++)
        vga_start[index] = 0;
}

void vga_cursor_hide(void)
{
    if (cursor_visible) {
        vga_start[vga_line * VGA_MAXCOL + vga_ch] = cursor_saved_char;
        cursor_visible = 0;
    }
}

void vga_cursor_reset(void)
{
    vga_cursor_hide();
    cursor_last_toggle = timer_read_ms();
    cursor_saved_char = vga_start[vga_line * VGA_MAXCOL + vga_ch];
    vga_start[vga_line * VGA_MAXCOL + vga_ch] = '_';
    cursor_visible = 1;
}

void vga_cursor_tick(void)
{
    unsigned int now = timer_read_ms();

    if (now - cursor_last_toggle < CURSOR_BLINK_PERIOD_MS)
        return;

    cursor_last_toggle = now;

    if (cursor_visible) {
        vga_cursor_hide();
    } else {
        cursor_saved_char = vga_start[vga_line * VGA_MAXCOL + vga_ch];
        vga_start[vga_line * VGA_MAXCOL + vga_ch] = '_';
        cursor_visible = 1;
    }
}

void vga_input_begin(void)
{
    vga_cursor_hide();
    input_active = 1;
    input_start_line = vga_line;
    input_start_ch = vga_ch;
    input_drawn_length = 0u;
    vga_cursor_reset();
}

void vga_input_update(const char *text, unsigned int length,
                      unsigned int cursor)
{
    unsigned int index;
    unsigned int draw_count;
    int position;

    if (!input_active)
        return;

    if (cursor > length)
        cursor = length;

    vga_cursor_hide();
    vga_line = input_start_line;
    vga_ch = input_start_ch;
    draw_count = length > input_drawn_length ? length : input_drawn_length;

    for (index = 0; index < draw_count; index++) {
        vga_start[vga_line * VGA_MAXCOL + vga_ch] =
            (index < length) ? (unsigned char)text[index] : 0;
        vga_ch++;

        if (vga_ch >= VGA_MAXCOL)
            vga_newline();
    }

    input_drawn_length = length;

    // Scrolling, if needed, has already adjusted input_start_line above.
    position = input_start_ch + (int)cursor;
    vga_line = input_start_line + position / VGA_MAXCOL;
    vga_ch = position % VGA_MAXCOL;

    if (vga_line >= VGA_MAXLINE) {
        vga_line = VGA_MAXLINE - 1;
        vga_ch = VGA_MAXCOL - 1;
    }

    vga_cursor_reset();
}

void vga_input_finish(void)
{
    vga_cursor_hide();
    input_active = 0;
    input_drawn_length = 0u;
}

void putch(char ch)
{
    vga_cursor_hide();

    if (ch == '\r')
        return;

    if (ch == '\b') {
        if (vga_ch > 0) {
            vga_ch--;
        } else if (vga_line > 0) {
            vga_line--;
            vga_ch = VGA_MAXCOL - 1;

            while (vga_ch > 0 &&
                   vga_start[vga_line * VGA_MAXCOL + vga_ch] == 0)
                vga_ch--;
        } else {
            return;
        }

        vga_start[vga_line * VGA_MAXCOL + vga_ch] = 0;
        return;
    }

    if (ch == '\n') {
        vga_newline();
        return;
    }

    vga_start[vga_line * VGA_MAXCOL + vga_ch] = (unsigned char)ch;
    vga_ch++;

    if (vga_ch >= VGA_MAXCOL)
        vga_newline();
}

void putstr(const char *str)
{
    while (*str != '\0') {
        putch(*str);
        str++;
    }
}

void putuint(unsigned int value)
{
    char digits[10];
    unsigned int count = 0;

    if (value == 0u) {
        putch('0');
        return;
    }

    while (value != 0u) {
        digits[count] = (char)('0' + (value % 10u));
        count++;
        value /= 10u;
    }

    while (count != 0u) {
        count--;
        putch(digits[count]);
    }
}

void putint(int value)
{
    unsigned int magnitude;

    if (value < 0) {
        putch('-');
        magnitude = 0u - (unsigned int)value;
    } else {
        magnitude = (unsigned int)value;
    }

    putuint(magnitude);
}
