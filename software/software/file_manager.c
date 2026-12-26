#include "file_manager.h"
#include "graphics.h"
#include "ui_theme.h"
#include "keyboard.h"
#include "romfs.h"
#include "ramfs.h"
#include "media.h"
#include "music.h"
#include "video.h"
#include "mp3.h"
#include "sys.h"

#define FM_ROWS 20u
#define FM_PATH_MAX 64u
#define FM_SIZE_X 850
#define FM_ROW_TOP 104
#define FM_ROW_HEIGHT 26
#define FM_KIND_ROMFS 0u
#define FM_KIND_RAMFS 1u
#define FM_KIND_MEDIA 2u

typedef struct {
    char path[FM_PATH_MAX];
    unsigned int size;
    unsigned int kind;
    unsigned int media_type;
    unsigned int media_index;
    unsigned int directory;
} fm_entry;

static unsigned int selected;
static unsigned int top;
static fm_entry selected_entry;
static int manager_initialized;
static char message[48];

static void copy_text(char *destination, const char *source,
                      unsigned int capacity)
{
    unsigned int index = 0u;
    while (index + 1u < capacity && source[index] != '\0') {
        destination[index] = source[index];
        index++;
    }
    destination[index] = '\0';
}

static int has_c_extension(const char *path)
{
    unsigned int length = 0u;
    while (path[length] != '\0')
        length++;
    return length >= 2u && path[length - 2u] == '.' &&
           (path[length - 1u] == 'c' || path[length - 1u] == 'C');
}

static unsigned int entry_count(void)
{
    return romfs_count() + ramfs_count() +
           media_count(MEDIA_TYPE_WAV) + media_count(MEDIA_TYPE_MP3) +
           media_count(MEDIA_TYPE_RLV) +
           (video_temp_free() < VIDEO_TEMP_CAPACITY ? 1u : 0u);
}

static void media_path(fm_entry *entry, const char *directory,
                       const char *name)
{
    unsigned int position = 0u;
    unsigned int index = 0u;
    while (directory[index] != '\0' && position + 1u < FM_PATH_MAX) {
        entry->path[position] = directory[index];
        position++;
        index++;
    }
    index = 0u;
    while (name[index] != '\0' && position + 1u < FM_PATH_MAX) {
        entry->path[position] = name[index];
        position++;
        index++;
    }
    entry->path[position] = '\0';
}

static int get_entry(unsigned int index, fm_entry *entry)
{
    romfs_file rom_file;
    ramfs_file ram_file;
    media_item item;
    unsigned int count = romfs_count();

    if (index < count) {
        if (romfs_stat(index, &rom_file) != 0)
            return 0;
        copy_text(entry->path, rom_file.path, FM_PATH_MAX);
        entry->size = rom_file.size;
        entry->kind = FM_KIND_ROMFS;
        entry->media_type = 0u;
        entry->media_index = 0u;
        entry->directory = 0u;
        return 1;
    }
    index -= count;

    count = ramfs_count();
    if (index < count) {
        if (ramfs_stat(index, &ram_file) != RAMFS_OK)
            return 0;
        copy_text(entry->path, ram_file.path, FM_PATH_MAX);
        entry->size = ram_file.size;
        entry->kind = FM_KIND_RAMFS;
        entry->media_type = 0u;
        entry->media_index = 0u;
        entry->directory = ram_file.state == RAMFS_STATE_DIRECTORY;
        return 1;
    }
    index -= count;

    count = media_count(MEDIA_TYPE_WAV);
    if (index < count) {
        if (media_stat(MEDIA_TYPE_WAV, index, &item) != MEDIA_OK)
            return 0;
        media_path(entry, "/music/", item.name);
        entry->size = item.size;
        entry->kind = FM_KIND_MEDIA;
        entry->media_type = MEDIA_TYPE_WAV;
        entry->media_index = index;
        entry->directory = 0u;
        return 1;
    }
    index -= count;

    count = media_count(MEDIA_TYPE_MP3);
    if (index < count) {
        if (media_stat(MEDIA_TYPE_MP3, index, &item) != MEDIA_OK)
            return 0;
        media_path(entry, "/music/", item.name);
        entry->size = item.size;
        entry->kind = FM_KIND_MEDIA;
        entry->media_type = MEDIA_TYPE_MP3;
        entry->media_index = index;
        entry->directory = 0u;
        return 1;
    }
    index -= count;

    count = media_count(MEDIA_TYPE_RLV);
    if (index < count) {
        if (media_stat(MEDIA_TYPE_RLV, index, &item) != MEDIA_OK)
            return 0;
        media_path(entry, "/video/", item.name);
        entry->size = item.size;
        entry->kind = FM_KIND_MEDIA;
        entry->media_type = MEDIA_TYPE_RLV;
        entry->media_index = index;
        entry->directory = 0u;
        return 1;
    }
    index -= count;

    if (index == 0u) {
        const char *name;
        unsigned int size;
        if (video_temp_stat(&name, &size) != VIDEO_LOAD_OK)
            return 0;
        media_path(entry, "/temp/", name);
        entry->size = size;
        entry->kind = FM_KIND_MEDIA;
        entry->media_type = MEDIA_TYPE_RLV;
        entry->media_index = MEDIA_MAX_PER_TYPE;
        entry->directory = 0u;
        return 1;
    }
    return 0;
}

static void draw_unsigned(int x, int y, unsigned int value,
                          unsigned char color)
{
    char digits[10];
    unsigned int count = 0u;
    if (value == 0u) {
        graphics_draw_char(x, y, '0', color, -1);
        return;
    }
    while (value != 0u) {
        digits[count] = (char)('0' + value % 10u);
        count++;
        value /= 10u;
    }
    while (count != 0u) {
        count--;
        graphics_draw_char(x, y, (unsigned char)digits[count], color, -1);
        x += 9;
    }
}

static void draw_path(int x, int y, const char *path,
                      unsigned char color)
{
    unsigned int index = 0u;
    while (path[index] != '\0' && index < 48u) {
        graphics_draw_char(x, y, (unsigned char)path[index], color, -1);
        x += 9;
        index++;
    }
}

static void draw_size(int y, const fm_entry *entry)
{
    if (entry->directory) {
        graphics_draw_text(FM_SIZE_X, y, "<dir>", UI_COLOR_YELLOW, -1);
        return;
    }
    if (entry->size >= 1048576u) {
        draw_unsigned(FM_SIZE_X, y, entry->size / 1048576u, UI_COLOR_ACCENT);
        graphics_draw_text(FM_SIZE_X + 54, y, "MiB", UI_COLOR_ACCENT, -1);
    } else if (entry->size >= 1024u) {
        draw_unsigned(FM_SIZE_X, y, entry->size / 1024u, UI_COLOR_ACCENT);
        graphics_draw_text(FM_SIZE_X + 54, y, "KiB", UI_COLOR_ACCENT, -1);
    } else {
        draw_unsigned(FM_SIZE_X, y, entry->size, UI_COLOR_ACCENT);
        graphics_draw_text(FM_SIZE_X + 72, y, "B", UI_COLOR_ACCENT, -1);
    }
}

static void draw_free_space(void)
{
    unsigned int used;
    unsigned int capacity;
    int x = 48;

    graphics_draw_text(x, 644, "Free KiB", UI_COLOR_MUTED, -1);
    x = 168;
    if (media_usage(MEDIA_TYPE_WAV, &used, &capacity) == MEDIA_OK) {
        graphics_draw_text(x, 644, "WAV:", UI_COLOR_ACCENT, -1);
        draw_unsigned(x + 44, 644, (capacity - used) / 1024u, UI_COLOR_ACCENT);
    }
    x = 360;
    if (media_usage(MEDIA_TYPE_MP3, &used, &capacity) == MEDIA_OK) {
        graphics_draw_text(x, 644, "MP3:", UI_COLOR_ACCENT, -1);
        draw_unsigned(x + 44, 644, (capacity - used) / 1024u, UI_COLOR_ACCENT);
    }
    x = 552;
    if (media_usage(MEDIA_TYPE_RLV, &used, &capacity) == MEDIA_OK) {
        graphics_draw_text(x, 644, "RLV:", UI_COLOR_ACCENT, -1);
        draw_unsigned(x + 44, 644, (capacity - used) / 1024u, UI_COLOR_ACCENT);
    }
    graphics_draw_text(768, 644, "TEMP:", UI_COLOR_YELLOW, -1);
    draw_unsigned(824, 644, video_temp_free() / 1024u, UI_COLOR_YELLOW);
}

static void draw_row(unsigned int row)
{
    fm_entry entry;
    int y = FM_ROW_TOP + (int)row * FM_ROW_HEIGHT;
    unsigned char color;

    graphics_rect(28, y - 5, 968, 24, UI_COLOR_BG);
    if (!get_entry(row + top, &entry))
        return;
    color = row + top == selected ? UI_COLOR_TEXT : UI_COLOR_MUTED;
    if (row + top == selected) {
        graphics_rect(28, y - 5, 968, 24, UI_COLOR_PANEL_ALT);
        graphics_rect(28, y - 5, 4, 24, UI_COLOR_TEXT);
    } else if ((row & 1u) != 0u) {
        graphics_rect(28, y - 5, 968, 24, UI_COLOR_PANEL);
    }
    graphics_rect(42, y, 12, 12,
                  entry.directory ? UI_COLOR_TEXT :
                  (entry.kind == FM_KIND_MEDIA ? UI_COLOR_MUTED :
                                                   UI_COLOR_BORDER));
    draw_path(64, y, entry.path, color);
    draw_size(y, &entry);
}

static void draw(void)
{
    unsigned int row;
    unsigned int count = entry_count();

    if (count == 0u)
        selected = 0u;
    else if (selected >= count)
        selected = count - 1u;
    if (selected < top)
        top = selected;
    if (selected >= top + FM_ROWS)
        top = selected - FM_ROWS + 1u;
    if (top > count || (count > FM_ROWS && top > count - FM_ROWS))
        top = count > FM_ROWS ? count - FM_ROWS : 0u;

    ui_draw_header("FILES", "ROMFS / RAMFS / MEDIA", UI_COLOR_YELLOW);
    graphics_rect(32, 68, 960, 26, UI_COLOR_PANEL_ALT);
    graphics_draw_text(64, 74, "Path", UI_COLOR_MUTED, -1);
    graphics_draw_text(FM_SIZE_X, 74, "Size", UI_COLOR_MUTED, -1);

    for (row = 0u; row < FM_ROWS; row++) {
        if (top + row >= count)
            break;
        draw_row(row);
    }

    draw_free_space();
    graphics_rect(32, 672, 960, 32, UI_COLOR_PANEL);
    graphics_rect(32, 672, 4, 32, UI_COLOR_YELLOW);
    graphics_draw_text(48, 680, message, UI_COLOR_TEXT, -1);
    ui_draw_footer("Up/Down: select   Left/Right: page   Enter: open   X: delete   Esc",
                   0);
    if (get_entry(selected, &selected_entry) == 0)
        selected_entry.path[0] = '\0';
}

static void redraw_both(void)
{
    draw();
    graphics_present_no_sync();
    draw();
}

static void redraw_selection(unsigned int old_selected, unsigned int old_top)
{
    if (selected < top)
        top = selected;
    if (selected >= top + FM_ROWS)
        top = selected - FM_ROWS + 1u;
    if (old_top != top) {
        redraw_both();
        return;
    }

    draw_row(old_selected - top);
    if (selected != old_selected)
        draw_row(selected - top);
    graphics_present_no_sync();
    draw_row(old_selected - top);
    if (selected != old_selected)
        draw_row(selected - top);
    if (get_entry(selected, &selected_entry) == 0)
        selected_entry.path[0] = '\0';
}

static void set_message(const char *text)
{
    copy_text(message, text, sizeof(message));
}

void file_manager_open(void)
{
    unsigned int count = entry_count();

    if (!manager_initialized) {
        selected = 0u;
        top = 0u;
        set_message("");
        manager_initialized = 1;
    }
    if (count == 0u)
        selected = 0u;
    else if (selected >= count)
        selected = count - 1u;
    draw();
    graphics_present_full();
    graphics_set_mode(DISPLAY_MODE_GRAPHICS);
}

void file_manager_shutdown(void)
{
    manager_initialized = 0;
    selected = 0u;
    top = 0u;
}

const char *file_manager_selected_path(void)
{
    return selected_entry.path;
}

int file_manager_handle_key(unsigned int key_type, unsigned int key_ascii)
{
    unsigned int count = entry_count();
    unsigned int old_selected = selected;
    unsigned int old_top = top;
    int navigation = 0;

    if (key_type == KEY_TYPE_UP && selected != 0u) {
        selected--;
        navigation = 1;
    } else if (key_type == KEY_TYPE_DOWN && selected + 1u < count) {
        selected++;
        navigation = 1;
    } else if (key_type == KEY_TYPE_LEFT) {
        selected = selected > FM_ROWS ? selected - FM_ROWS : 0u;
        navigation = 1;
    } else if (key_type == KEY_TYPE_RIGHT) {
        selected += FM_ROWS;
        if (selected >= count && count != 0u)
            selected = count - 1u;
        navigation = 1;
    } else if ((key_type == KEY_TYPE_BACKSPACE ||
                (key_type == KEY_TYPE_CHAR &&
                 (key_ascii == (unsigned int)'x' ||
                  key_ascii == (unsigned int)'X'))) &&
               get_entry(selected, &selected_entry)) {
        if (selected_entry.kind == FM_KIND_ROMFS) {
            set_message("ROMFS files are read-only");
        } else if (selected_entry.kind == FM_KIND_RAMFS) {
            int status = ramfs_remove(selected_entry.path);
            set_message(status == RAMFS_OK ? "RAMFS entry deleted" :
                        "Delete failed: missing or non-empty directory");
        } else {
            int status;
            if (selected_entry.media_type == MEDIA_TYPE_RLV)
                status = selected_entry.media_index == MEDIA_MAX_PER_TYPE ?
                         video_remove_temp() :
                         video_remove_index(selected_entry.media_index);
            else
                status = music_remove_media(selected_entry.media_type,
                                            selected_entry.media_index);
            set_message(status == 0 ? "Media file deleted" :
                                      "Media delete failed");
        }
    } else if (key_type == KEY_TYPE_ENTER && get_entry(selected, &selected_entry)) {
        if (selected_entry.directory) {
            set_message("Directory entries are managed in Terminal");
        } else if (selected_entry.kind != FM_KIND_MEDIA) {
            if (selected_entry.kind == FM_KIND_ROMFS &&
                has_c_extension(selected_entry.path)) {
                set_message("ROMFS C sources are read-only");
            } else {
                return has_c_extension(selected_entry.path) ? FM_ACTION_CODE :
                                                              FM_ACTION_TEXT;
            }
        } else if (selected_entry.media_type == MEDIA_TYPE_RLV) {
            int status = selected_entry.media_index == MEDIA_MAX_PER_TYPE ?
                         video_play_temp() :
                         video_play_index(selected_entry.media_index);
            if (status == VIDEO_LOAD_OK)
                return FM_ACTION_VIDEO;
            set_message("Cannot open this RLV video");
        } else {
            int status = music_play_media(selected_entry.media_type,
                                          selected_entry.media_index);
            if (status == MUSIC_LOAD_OK)
                return FM_ACTION_MUSIC;
            if (selected_entry.media_type == MEDIA_TYPE_MP3 &&
                status == MP3_LOAD_NO_TABLES)
                set_message("Load MP3 tables first: mp3tabload bytes");
            else
                set_message("Cannot open or decode this audio file");
        }
    } else {
        return FM_ACTION_NONE;
    }

    if (navigation)
        redraw_selection(old_selected, old_top);
    else
        redraw_both();
    return FM_ACTION_NONE;
}
