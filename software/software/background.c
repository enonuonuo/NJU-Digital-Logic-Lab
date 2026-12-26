#include "background.h"
#include "desktop_assets.h"
#include "graphics.h"
#include "desktop.h"
#include "dma.h"
#include "uart_stream.h"
#include "timer.h"
#include "music.h"
#include "flash_blob.h"
#include "flash_layout.h"

#define BG_DATA_ADDRESS  0x10c00000u
#define BG_DATA_CAPACITY 0x00100000u
#define BG_MAX_SIZE      (BG_DATA_CAPACITY - 0x1000u)
#define BG_PIXELS        (DESKTOP_BG_WIDTH * DESKTOP_BG_HEIGHT)
#define BG_PREVIEW_PIXELS (DESKTOP_BG_PREVIEW_WIDTH * DESKTOP_BG_PREVIEW_HEIGHT)
#define DDR_STATUS       (*(volatile unsigned int *)0x00500000u)

static volatile unsigned char *const full_data =
    (volatile unsigned char *)BG_DATA_ADDRESS;
static unsigned int full_size;
static int full_valid;

int background_validate(const volatile unsigned char *data, unsigned int size)
{
    unsigned int position = 0u;
    unsigned int pixels = 0u;

    while (position < size) {
        unsigned int control = data[position++];
        unsigned int count = control <= 127u ? control + 1u : 257u - control;

        if (count > BG_PIXELS - pixels)
            return 0;
        if (control <= 127u) {
            if (count > size - position)
                return 0;
            position += count;
        } else {
            if (position >= size)
                return 0;
            position++;
        }
        pixels += count;
    }
    return pixels == BG_PIXELS;
}

int background_preview_selftest(void)
{
    unsigned int position = 0u;
    unsigned int pixels = 0u;

    while (position < desktop_bg_preview_rle_size) {
        unsigned int control = desktop_bg_preview_rle[position++];
        unsigned int count = control <= 127u ? control + 1u : 257u - control;
        if (count > BG_PREVIEW_PIXELS - pixels)
            return 0;
        if (control <= 127u) {
            if (count > desktop_bg_preview_rle_size - position)
                return 0;
            position += count;
        } else {
            if (position >= desktop_bg_preview_rle_size)
                return 0;
            position++;
        }
        pixels += count;
    }
    return pixels == BG_PREVIEW_PIXELS;
}

static void draw_preview_pixel(unsigned int pixel, unsigned char color)
{
    unsigned int x = pixel % DESKTOP_BG_PREVIEW_WIDTH;
    unsigned int y = pixel / DESKTOP_BG_PREVIEW_WIDTH;
    unsigned int left = x * DESKTOP_BG_WIDTH / DESKTOP_BG_PREVIEW_WIDTH;
    unsigned int right = (x + 1u) * DESKTOP_BG_WIDTH / DESKTOP_BG_PREVIEW_WIDTH;
    unsigned int top = y * DESKTOP_BG_HEIGHT / DESKTOP_BG_PREVIEW_HEIGHT;
    unsigned int bottom = (y + 1u) * DESKTOP_BG_HEIGHT / DESKTOP_BG_PREVIEW_HEIGHT;

    /* Fractional nearest-neighbour scaling supports the 384x288 fallback
       without assuming an integer scale factor. */
    graphics_rect((int)left, (int)top, (int)(right - left),
                  (int)(bottom - top), color);
}

static void draw_preview(void)
{
    unsigned int position = 0u;
    unsigned int pixel = 0u;

    while (position < desktop_bg_preview_rle_size) {
        unsigned int control = desktop_bg_preview_rle[position++];
        unsigned int count = control <= 127u ? control + 1u : 257u - control;
        unsigned int index;
        if (control <= 127u) {
            for (index = 0u; index < count; index++) {
                draw_preview_pixel(pixel++, desktop_bg_preview_rle[position++]);
            }
        } else {
            unsigned char color = desktop_bg_preview_rle[position++];
            for (index = 0u; index < count; index++)
                draw_preview_pixel(pixel++, color);
        }
    }
}

void background_draw(void)
{
    if (full_valid) {
        unsigned int front;
        unsigned int back;
        graphics_get_buffer_pair(&front, &back);
        (void)front;
        if (dma_start(DMA_MODE_RLE,
                      dma_cpu_address_to_offset(BG_DATA_ADDRESS), back,
                      full_size, BG_PIXELS, 0u) == DMA_OK &&
            dma_wait(2000u) == DMA_OK)
            return;
    }

    /* The small built-in preview also covers a missing or failed DMA transfer. */
    if (background_preview_selftest())
        draw_preview();
    else
        graphics_fill(COLOR_DESKTOP);
}

int background_uart_load(unsigned int size)
{
    unsigned int received = 0u;
    unsigned int start_ms;
    unsigned int last_byte_ms;
    int status = BG_LOAD_OK;

    if (size == 0u || size > BG_MAX_SIZE)
        return BG_LOAD_BAD_SIZE;
    if ((DDR_STATUS & 1u) == 0u)
        return BG_LOAD_DDR;

    full_valid = 0;
    full_size = 0u;
    uart_stream_begin();
    start_ms = timer_read_ms();
    last_byte_ms = start_ms;
    while (received < size) {
        unsigned char value;
        unsigned int now;
        music_tick();
        now = timer_read_ms();
        if (uart_stream_read(&value)) {
            full_data[received] = value;
            received++;
            last_byte_ms = now;
        } else if ((received == 0u && now - start_ms > 30000u) ||
                   (received != 0u && now - last_byte_ms > 10000u)) {
            status = BG_LOAD_TIMEOUT;
            break;
        }
        if (uart_stream_overflowed()) {
            status = BG_LOAD_OVERFLOW;
            break;
        }
    }
    uart_stream_end();
    if (status != BG_LOAD_OK)
        return status;
    if (!background_validate(full_data, size))
        return BG_LOAD_FORMAT;

    full_size = size;
    full_valid = 1;
    desktop_invalidate();
    return BG_LOAD_OK;
}

int background_save_flash(void)
{
    if (!full_valid)
        return FLASH_BLOB_EMPTY;
    return flash_blob_save(FLASH_BACKGROUND_BASE, FLASH_BACKGROUND_CAPACITY,
                           FLASH_MAGIC_BACKGROUND,
                           (const unsigned char *)full_data, full_size);
}

int background_restore_flash(void)
{
    unsigned int size = 0u;
    int status;

    full_valid = 0;
    full_size = 0u;
    status = flash_blob_load(FLASH_BACKGROUND_BASE, FLASH_BACKGROUND_CAPACITY,
                             FLASH_MAGIC_BACKGROUND,
                             (unsigned char *)full_data, BG_MAX_SIZE, &size);
    if (status != FLASH_BLOB_OK)
        return status;
    if (!background_validate(full_data, size))
        return FLASH_BLOB_ERROR;

    full_size = size;
    full_valid = 1;
    desktop_invalidate();
    return FLASH_BLOB_OK;
}
