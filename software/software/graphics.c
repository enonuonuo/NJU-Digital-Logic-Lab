#include "graphics.h"
#include "font_data.h"
#include "dma.h"

#define DDR_WINDOW_ADDRESS       0x10000000u
#define DISPLAY_CTRL_ADDRESS     0x0020f000u
#define DISPLAY_BASE_ADDRESS     0x0020f004u

#define DISPLAY_CONTROL  (*(volatile unsigned int *)DISPLAY_CTRL_ADDRESS)
#define DISPLAY_BASE     (*(volatile unsigned int *)DISPLAY_BASE_ADDRESS)

static volatile unsigned int *graphics_vram =
    (volatile unsigned int *)(DDR_WINDOW_ADDRESS +
                              GFX_DESKTOP_BUFFER1_OFFSET);
static unsigned int back_buffer_offset = GFX_DESKTOP_BUFFER1_OFFSET;
static unsigned int front_buffer_offset = GFX_DESKTOP_BUFFER0_OFFSET;
static int dirty_left;
static int dirty_top;
static int dirty_right;
static int dirty_bottom;
static int dirty_valid;

static void graphics_mark_dirty(int left, int top, int right, int bottom)
{
    if (left < 0)
        left = 0;
    if (top < 0)
        top = 0;
    if (right > GFX_WIDTH)
        right = GFX_WIDTH;
    if (bottom > GFX_HEIGHT)
        bottom = GFX_HEIGHT;
    if (left >= right || top >= bottom)
        return;

    if (!dirty_valid) {
        dirty_left = left;
        dirty_top = top;
        dirty_right = right;
        dirty_bottom = bottom;
        dirty_valid = 1;
    } else {
        if (left < dirty_left)
            dirty_left = left;
        if (top < dirty_top)
            dirty_top = top;
        if (right > dirty_right)
            dirty_right = right;
        if (bottom > dirty_bottom)
            dirty_bottom = bottom;
    }
}

void graphics_set_mode(unsigned int mode)
{
    DISPLAY_CONTROL = mode;
}

void graphics_use_buffer_pair(unsigned int front_offset,
                              unsigned int back_offset)
{
    front_buffer_offset = front_offset;
    back_buffer_offset = back_offset;
    graphics_vram = (volatile unsigned int *)(DDR_WINDOW_ADDRESS +
                                              back_buffer_offset);
    dirty_valid = 0;
}

void graphics_get_buffer_pair(unsigned int *front_offset,
                              unsigned int *back_offset)
{
    *front_offset = front_buffer_offset;
    *back_offset = back_buffer_offset;
}

void graphics_show_front(void)
{
    DISPLAY_BASE = front_buffer_offset;
    dirty_valid = 0;
}

static void graphics_flip(void)
{
    unsigned int completed_offset = back_buffer_offset;

    /* Every DDR write is synchronous at the CPU, so the back buffer is complete. */
    DISPLAY_BASE = completed_offset;
    back_buffer_offset = front_buffer_offset;
    front_buffer_offset = completed_offset;
    graphics_vram = (volatile unsigned int *)(DDR_WINDOW_ADDRESS +
                                              back_buffer_offset);
}

void graphics_present(void)
{
    volatile const unsigned int *front;
    unsigned int left;
    unsigned int right;
    unsigned int x;
    unsigned int y;

    graphics_flip();
    if (!dirty_valid)
        return;

    /* Keep the next back buffer identical in the region just modified. */
    front = (volatile const unsigned int *)(DDR_WINDOW_ADDRESS +
                                            front_buffer_offset);
    left = (unsigned int)dirty_left >> 2;
    right = ((unsigned int)dirty_right + 3u) >> 2;
    for (y = (unsigned int)dirty_top; y < (unsigned int)dirty_bottom; y++) {
        unsigned int row = (y * (unsigned int)GFX_WIDTH) >> 2;

        for (x = left; x < right; x++)
            graphics_vram[row + x] = front[row + x];
    }
    dirty_valid = 0;
}

void graphics_present_no_sync(void)
{
    /* The caller completely redraws every changing region before each flip. */
    graphics_flip();
    dirty_valid = 0;
}

void graphics_present_full(void)
{
    volatile const unsigned int *front;
    unsigned int index;

    graphics_flip();
    front = (volatile const unsigned int *)(DDR_WINDOW_ADDRESS +
                                            front_buffer_offset);

    /* A newly opened full-screen UI must initialize both buffers once.  A
       1024x768 frame is 768 KiB, so use burst DMA instead of 196608 CPU
       read/write iterations.  Retain a CPU fallback for a busy or failed DMA. */
    if (dma_start(DMA_MODE_COPY, front_buffer_offset, back_buffer_offset,
                  GFX_FRAME_BYTES, 0u, 0u) == DMA_OK &&
        dma_wait(2000u) == DMA_OK) {
        dirty_valid = 0;
        return;
    }

    for (index = 0u; index < (unsigned int)(GFX_WIDTH * GFX_HEIGHT / 4);
         index++)
        graphics_vram[index] = front[index];
    dirty_valid = 0;
}

void graphics_pixel(int x, int y, unsigned char color)
{
    unsigned int address;

    if (x < 0 || x >= GFX_WIDTH || y < 0 || y >= GFX_HEIGHT)
        return;

    address = (unsigned int)y * (unsigned int)GFX_WIDTH + (unsigned int)x;
    ((volatile unsigned char *)graphics_vram)[address] = color;
    graphics_mark_dirty(x, y, x + 1, y + 1);
}

void graphics_fill(unsigned char color)
{
    unsigned int color_word = (unsigned int)color * 0x01010101u;
    unsigned int index;

    graphics_mark_dirty(0, 0, GFX_WIDTH, GFX_HEIGHT);
    if (dma_start(DMA_MODE_FILL, 0u, back_buffer_offset,
                  GFX_FRAME_BYTES, 0u, color_word) == DMA_OK &&
        dma_wait(2000u) == DMA_OK)
        return;

    for (index = 0u; index < (unsigned int)(GFX_WIDTH * GFX_HEIGHT / 4);
         index++)
        graphics_vram[index] = color_word;
}

void graphics_rect(int x, int y, int width, int height, unsigned char color)
{
    int x_start = x;
    int y_start = y;
    int x_end = x + width;
    int y_end = y + height;
    int draw_x;
    int draw_y;

    if (x_start < 0)
        x_start = 0;
    if (y_start < 0)
        y_start = 0;
    if (x_end > GFX_WIDTH)
        x_end = GFX_WIDTH;
    if (y_end > GFX_HEIGHT)
        y_end = GFX_HEIGHT;
    if (x_start >= x_end || y_start >= y_end)
        return;

    graphics_mark_dirty(x_start, y_start, x_end, y_end);
    for (draw_y = y_start; draw_y < y_end; draw_y++) {
        volatile unsigned char *row =
            (volatile unsigned char *)graphics_vram +
            (unsigned int)draw_y * GFX_WIDTH;
        unsigned int color_word = (unsigned int)color * 0x01010101u;

        draw_x = x_start;
        while (draw_x < x_end && (draw_x & 3) != 0) {
            row[draw_x] = color;
            draw_x++;
        }
        while (draw_x + 4 <= x_end) {
            graphics_vram[((unsigned int)draw_y * GFX_WIDTH +
                           (unsigned int)draw_x) >> 2] = color_word;
            draw_x += 4;
        }
        while (draw_x < x_end) {
            row[draw_x] = color;
            draw_x++;
        }
    }
}

void graphics_draw_char(int x, int y, unsigned char ch,
                        unsigned char foreground, int background)
{
    int row;
    int column;
    unsigned int bits;

    for (row = 0; row < 16; row++) {
        bits = (unsigned int)vga_font[(unsigned int)ch * 16u +
                                      (unsigned int)row];

        for (column = 0; column < 9; column++) {
            if ((bits & (1u << (unsigned int)column)) != 0u)
                graphics_pixel(x + column, y + row, foreground);
            else if (background >= 0)
                graphics_pixel(x + column, y + row,
                               (unsigned char)background);
        }
    }
}

void graphics_draw_text(int x, int y, const char *text,
                        unsigned char foreground, int background)
{
    while (*text != '\0') {
        graphics_draw_char(x, y, (unsigned char)*text,
                           foreground, background);
        x += 9;
        text++;
    }
}


static int graphics_abs(int value)
{
    return value < 0 ? -value : value;
}

void graphics_line(int x0, int y0, int x1, int y1, unsigned char color)
{
    int dx = graphics_abs(x1 - x0);
    int sx = x0 < x1 ? 1 : -1;
    int dy = -graphics_abs(y1 - y0);
    int sy = y0 < y1 ? 1 : -1;
    int error = dx + dy;
    int doubled_error;

    while (1) {
        graphics_pixel(x0, y0, color);

        if (x0 == x1 && y0 == y1)
            break;

        doubled_error = error * 2;

        if (doubled_error >= dy) {
            error += dy;
            x0 += sx;
        }

        if (doubled_error <= dx) {
            error += dx;
            y0 += sy;
        }
    }
}

void graphics_draw_rle(int x, int y, int width, int height,
                       const unsigned char *data, unsigned int size)
{
    unsigned int position = 0u;
    int draw_x = 0;
    int draw_y = 0;

    graphics_mark_dirty(x, y, x + width, y + height);
    while (position + 1u < size && draw_y < height) {
        unsigned int count = data[position++];
        unsigned char color = data[position++];

        while (count != 0u && draw_y < height) {
            volatile unsigned char *pixel =
                (volatile unsigned char *)graphics_vram +
                (unsigned int)(y + draw_y) * GFX_WIDTH +
                (unsigned int)(x + draw_x);

            if (((x + draw_x) & 3) == 0 && count >= 4u &&
                draw_x + 4 <= width) {
                graphics_vram[((unsigned int)(y + draw_y) * GFX_WIDTH +
                               (unsigned int)(x + draw_x)) >> 2] =
                    (unsigned int)color * 0x01010101u;
                count -= 4u;
                draw_x += 4;
            } else {
                *pixel = color;
                count--;
                draw_x++;
            }

            if (draw_x == width) {
                draw_x = 0;
                draw_y++;
            }
        }
    }
}

void graphics_draw_packbits(int x, int y, int width, int height,
                            const unsigned char *data, unsigned int size)
{
    unsigned int position = 0u;
    unsigned int output = 0u;
    unsigned int total = (unsigned int)(width * height);
    int draw_x = 0;
    int draw_y = 0;

    graphics_mark_dirty(x, y, x + width, y + height);
    while (position < size && output < total) {
        unsigned int control = data[position++];
        int literal = control <= 127u;
        unsigned int count = literal ? control + 1u : 257u - control;
        unsigned char repeated = 0u;

        if (count > total - output)
            return;
        if (literal) {
            if (count > size - position)
                return;
        } else {
            if (position >= size)
                return;
            repeated = data[position++];
        }

        while (count != 0u) {
            unsigned char color = literal ? data[position++] : repeated;
            volatile unsigned char *pixel =
                (volatile unsigned char *)graphics_vram +
                (unsigned int)(y + draw_y) * GFX_WIDTH +
                (unsigned int)(x + draw_x);
            *pixel = color;
            output++;
            count--;
            draw_x++;
            if (draw_x == width) {
                draw_x = 0;
                draw_y++;
            }
        }
    }
}

void graphics_draw_mono_x3(int x, int y, int width, int height,
                           const unsigned char *data,
                           unsigned char foreground, unsigned char background)
{
    unsigned int expanded[GFX_WIDTH / 4];
    unsigned char *expanded_bytes = (unsigned char *)expanded;
    unsigned int word_count = (unsigned int)(width * 3) >> 2;
    int source_x;
    int source_y;
    int repeat;
    unsigned int word_index;

    if ((width & 7) != 0 || (x & 3) != 0 || width * 3 > GFX_WIDTH)
        return;

    graphics_mark_dirty(x, y, x + width * 3, y + height * 3);
    for (source_y = 0; source_y < height; source_y++) {
        const unsigned char *packed = data + source_y * (width >> 3);
        volatile unsigned int *destination =
            graphics_vram + (((unsigned int)(y + source_y * 3) * GFX_WIDTH +
                              (unsigned int)x) >> 2);

        for (source_x = 0; source_x < width; source_x++) {
            unsigned char color =
                (packed[source_x >> 3] & (0x80u >> (source_x & 7))) != 0u ?
                foreground : background;
            expanded_bytes[source_x * 3] = color;
            expanded_bytes[source_x * 3 + 1] = color;
            expanded_bytes[source_x * 3 + 2] = color;
        }

        /* Pack each expanded scanline once, then write it to three DDR rows. */
        for (word_index = 0u; word_index < word_count; word_index++) {
            unsigned int byte_index = word_index * 4u;

            expanded[word_index] = (unsigned int)expanded_bytes[byte_index] |
                ((unsigned int)expanded_bytes[byte_index + 1u] << 8) |
                ((unsigned int)expanded_bytes[byte_index + 2u] << 16) |
                ((unsigned int)expanded_bytes[byte_index + 3u] << 24);
        }

        for (repeat = 0; repeat < 3; repeat++) {
            volatile unsigned int *row = destination +
                (unsigned int)repeat * (GFX_WIDTH / 4);

            for (word_index = 0u; word_index < word_count; word_index++)
                row[word_index] = expanded[word_index];
        }
    }
}

void graphics_circle(int center_x, int center_y, int radius,
                     unsigned char color)
{
    int offset_x;
    int offset_y;
    int radius_squared = radius * radius;

    for (offset_y = -radius; offset_y <= radius; offset_y++) {
        for (offset_x = -radius; offset_x <= radius; offset_x++) {
            if (offset_x * offset_x + offset_y * offset_y <= radius_squared) {
                graphics_pixel(center_x + offset_x,
                               center_y + offset_y, color);
            }
        }
    }
}
