#include "desktop.h"
#include "desktop_assets.h"
#include "background.h"
#include "graphics.h"
#include "ui_theme.h"
#include "keyboard.h"
#include "tasks.h"
#include "music.h"

#define ICON_COUNT   6u
#define ICON_WIDTH   288
#define ICON_HEIGHT  208
#define ICON_TOP     92
#define ICON_ROW_GAP 244

static unsigned int selected_icon;
static unsigned int desktop_front_offset;
static unsigned int desktop_back_offset;
static int desktop_initialized;
static int last_audio_state = -1;
static unsigned int last_task_count = 0xffffffffu;

static void remember_buffers(void)
{
    graphics_get_buffer_pair(&desktop_front_offset, &desktop_back_offset);
}

static int icon_x(unsigned int index)
{
    return 48 + (int)(index % 3u) * 320;
}

static int icon_y(unsigned int index)
{
    return ICON_TOP + (int)(index / 3u) * ICON_ROW_GAP;
}

static unsigned char icon_accent(unsigned int index)
{
    (void)index;
    return UI_COLOR_TEXT;
}

static int rle_is_valid(const unsigned char *data, unsigned int size,
                        unsigned int expected_pixels)
{
    unsigned int position = 0u;
    unsigned int pixels = 0u;

    while (position + 1u < size) {
        unsigned int count = data[position];

        if (count == 0u || count > expected_pixels - pixels)
            return 0;
        pixels += count;
        position += 2u;
    }

    return position == size && pixels == expected_pixels;
}

unsigned int desktop_asset_selftest(void)
{
    unsigned int failures = 0u;

    if (!rle_is_valid(terminal_icon_rle, terminal_icon_rle_size, 96u * 96u))
        failures |= 1u;
    if (!rle_is_valid(music_icon_rle, music_icon_rle_size, 96u * 96u))
        failures |= 2u;
    if (!rle_is_valid(video_icon_rle, video_icon_rle_size, 96u * 96u))
        failures |= 4u;
    if (!rle_is_valid(calculator_icon_rle, calculator_icon_rle_size, 96u * 96u))
        failures |= 8u;
    if (!rle_is_valid(files_icon_rle, files_icon_rle_size, 96u * 96u))
        failures |= 32u;
    if (!background_preview_selftest())
        failures |= 16u;
    if (!rle_is_valid(code_icon_rle, code_icon_rle_size, 96u * 96u))
        failures |= 64u;
    return failures;
}

static void draw_icon_border(int x, int y, int selected)
{
    unsigned char border = selected ? UI_COLOR_SELECT : UI_COLOR_PANEL;
    int right = x + ICON_WIDTH - 3;

    graphics_rect(x, y, ICON_WIDTH, 3, border);
    graphics_rect(x, y + ICON_HEIGHT - 3, ICON_WIDTH, 3, border);
    graphics_rect(x, y, 3, ICON_HEIGHT, border);
    graphics_rect(right, y, 3, ICON_HEIGHT, border);
}

static void draw_icon_image(unsigned int index, int x, int y)
{
    int image_x = x + 28;
    int image_y = y + 54;

    if (index == 0u) {
        graphics_draw_rle(image_x, image_y, 96, 96,
                          terminal_icon_rle, terminal_icon_rle_size);
    } else if (index == 1u) {
        graphics_draw_rle(image_x, image_y, 96, 96,
                          music_icon_rle, music_icon_rle_size);
    } else if (index == 2u) {
        graphics_draw_rle(image_x, image_y, 96, 96,
                          video_icon_rle, video_icon_rle_size);
    } else if (index == 3u) {
        graphics_draw_rle(image_x, image_y, 96, 96,
                          calculator_icon_rle, calculator_icon_rle_size);
    } else if (index == 4u) {
        graphics_draw_rle(image_x, image_y, 96, 96,
                          files_icon_rle, files_icon_rle_size);
    } else {
        graphics_draw_rle(image_x, image_y, 96, 96,
                          code_icon_rle, code_icon_rle_size);
    }
}

static const char *icon_label(unsigned int index)
{
    static const char *const labels[ICON_COUNT] = {
        "Terminal", "Music", "Video", "Calc", "Files", "Code"
    };
    return labels[index];
}

static void draw_icon(unsigned int index)
{
    int x = icon_x(index);
    int y = icon_y(index);
    int selected = index == selected_icon;

    ui_draw_panel(x, y, ICON_WIDTH, ICON_HEIGHT, icon_accent(index));
    draw_icon_image(index, x, y);
    graphics_draw_text(x + 152, y + 76, icon_label(index), UI_COLOR_TEXT, -1);
    draw_icon_border(x, y, selected);
    graphics_circle(x + 254, y + 180, 4,
                    tasks_is_running((task_id)index) ? UI_COLOR_GREEN :
                                                       UI_COLOR_BORDER);
}

static void draw_task_status(void)
{
    unsigned int index;

    for (index = 0u; index < ICON_COUNT; index++) {
        int x = icon_x(index);
        int y = icon_y(index);
        graphics_circle(x + 254, y + 180, 5, UI_COLOR_PANEL);
        graphics_circle(x + 254, y + 180, 4,
                        tasks_is_running((task_id)index) ? UI_COLOR_GREEN :
                                                           UI_COLOR_BORDER);
    }
}

void desktop_invalidate(void)
{
    desktop_initialized = 0;
}

void desktop_open(void)
{
    unsigned int index;

    if (desktop_initialized) {
        graphics_use_buffer_pair(desktop_front_offset, desktop_back_offset);
        graphics_show_front();
        draw_task_status();
        graphics_present_no_sync();
        draw_task_status();
        remember_buffers();
        graphics_set_mode(DISPLAY_MODE_GRAPHICS);
        return;
    }

    selected_icon = 0;
    graphics_use_buffer_pair(GFX_DESKTOP_BUFFER0_OFFSET,
                             GFX_DESKTOP_BUFFER1_OFFSET);
    graphics_fill(UI_COLOR_BG);
    background_draw();

    for (index = 0u; index < ICON_COUNT; index++)
        draw_icon(index);

    draw_task_status();

    graphics_present_full();
    remember_buffers();
    desktop_initialized = 1;
    graphics_set_mode(DISPLAY_MODE_GRAPHICS);
}

void desktop_tick(void)
{
    int audio = music_is_playing();
    unsigned int count = tasks_running_count();

    if (!desktop_initialized ||
        (audio == last_audio_state && count == last_task_count))
        return;

    graphics_use_buffer_pair(desktop_front_offset, desktop_back_offset);
    draw_task_status();
    graphics_present_no_sync();
    draw_task_status();
    remember_buffers();
    last_audio_state = audio;
    last_task_count = count;
}

static void draw_selection_change(unsigned int old_selection)
{
    draw_icon_border(icon_x(old_selection), icon_y(old_selection), 0);
    draw_icon_border(icon_x(selected_icon), icon_y(selected_icon), 1);
}

static void change_selection(unsigned int new_selection)
{
    unsigned int old_selection = selected_icon;

    if (new_selection == old_selection)
        return;

    selected_icon = new_selection;
    draw_selection_change(old_selection);
    graphics_present_no_sync();

    draw_selection_change(old_selection);
    remember_buffers();
}

int desktop_handle_key(unsigned int key_type, unsigned int key_ascii)
{
    if (key_type == KEY_TYPE_BACKSPACE ||
        (key_type == KEY_TYPE_CHAR &&
         (key_ascii == (unsigned int)'x' || key_ascii == (unsigned int)'X')))
        return DESKTOP_ACTION_CLOSE;

    if (key_type == KEY_TYPE_LEFT) {
        change_selection(selected_icon == 0u ? ICON_COUNT - 1u :
                                            selected_icon - 1u);
        return DESKTOP_ACTION_NONE;
    }

    if (key_type == KEY_TYPE_RIGHT) {
        change_selection(selected_icon == ICON_COUNT - 1u ? 0u :
                                                         selected_icon + 1u);
        return DESKTOP_ACTION_NONE;
    }

    if (key_type == KEY_TYPE_UP || key_type == KEY_TYPE_DOWN) {
        change_selection(selected_icon < 3u ? selected_icon + 3u :
                                            selected_icon - 3u);
        return DESKTOP_ACTION_NONE;
    }

    if (key_type == KEY_TYPE_ENTER)
        return (int)selected_icon + DESKTOP_ACTION_TERMINAL;

    return DESKTOP_ACTION_NONE;
}

task_id desktop_selected_task(void)
{
    return (task_id)selected_icon;
}
