#include "vi.h"
#include "sys.h"
#include "timer.h"
#include "keyboard.h"
#include "ramfs.h"

#define VI_TEXT_ROWS       (VGA_MAXLINE - 2u)
#define VI_COMMAND_MAX     15u
#define VI_BLINK_PERIOD_MS 500u

static unsigned char *const buffer = (unsigned char *)RAMFS_SCRATCH_ADDR;
static volatile unsigned char *const vga =
    (volatile unsigned char *)VGA_START;

static char file_path[RAMFS_PATH_MAX];
static unsigned int text_length_value;
static unsigned int cursor_offset;
static unsigned int top_line;
static int modified;
static int active;
static int command_mode;
static char command[VI_COMMAND_MAX + 1u];
static unsigned int command_length;
static char status_message[48];
static int cursor_on;
static int cursor_cell;
static unsigned char cursor_character;
static unsigned int last_cursor_toggle;

static void string_copy(char *destination, const char *source)
{
    while (*source != '\0') {
        *destination = *source;
        destination++;
        source++;
    }
    *destination = '\0';
}

static int string_equal(const char *left, const char *right)
{
    while (*left != '\0' && *left == *right) {
        left++;
        right++;
    }
    return *left == *right;
}

static void draw_text(unsigned int row, unsigned int column,
                      const char *text)
{
    while (*text != '\0' && column < (unsigned int)VGA_MAXCOL) {
        vga[row * (unsigned int)VGA_MAXCOL + column] = (unsigned char)*text;
        text++;
        column++;
    }
}

static void set_status(const char *message)
{
    string_copy(status_message, message);
}

static void cursor_position(unsigned int *line, unsigned int *column)
{
    unsigned int index;

    *line = 0u;
    *column = 0u;
    for (index = 0u; index < cursor_offset; index++) {
        if (buffer[index] == (unsigned char)'\n') {
            (*line)++;
            *column = 0u;
        } else {
            (*column)++;
        }
    }
}

static void render(void)
{
    unsigned int cursor_line;
    unsigned int cursor_column;
    unsigned int horizontal;
    unsigned int line;
    unsigned int row;
    unsigned int column;
    unsigned int offset;

    vga_init();
    draw_text(0u, 0u, "vi-lite ");
    draw_text(0u, 8u, modified ? "[+] " : "    ");
    draw_text(0u, 12u, file_path);

    cursor_position(&cursor_line, &cursor_column);
    if (cursor_line < top_line)
        top_line = cursor_line;
    if (cursor_line >= top_line + VI_TEXT_ROWS)
        top_line = cursor_line - VI_TEXT_ROWS + 1u;

    horizontal = cursor_column >= (unsigned int)VGA_MAXCOL ?
                 cursor_column - (unsigned int)VGA_MAXCOL + 1u : 0u;

    offset = 0u;
    line = 0u;
    while (line < top_line && offset < text_length_value) {
        if (buffer[offset] == (unsigned char)'\n')
            line++;
        offset++;
    }

    row = 0u;
    while (row < VI_TEXT_ROWS && offset <= text_length_value) {
        column = 0u;
        while (offset < text_length_value &&
               buffer[offset] != (unsigned char)'\n') {
            if (column >= horizontal &&
                column < horizontal + (unsigned int)VGA_MAXCOL) {
                vga[(row + 1u) * (unsigned int)VGA_MAXCOL +
                    column - horizontal] = buffer[offset];
            }
            column++;
            offset++;
        }

        if (offset < text_length_value &&
            buffer[offset] == (unsigned char)'\n')
            offset++;
        row++;
    }

    if (command_mode) {
        draw_text((unsigned int)VGA_MAXLINE - 1u, 0u, ":");
        draw_text((unsigned int)VGA_MAXLINE - 1u, 1u, command);
        draw_text((unsigned int)VGA_MAXLINE - 1u, 20u, "Esc: background");
        cursor_cell = (VGA_MAXLINE - 1) * VGA_MAXCOL +
                      (int)command_length + 1;
        cursor_character = (unsigned char)' ';
    } else {
        draw_text((unsigned int)VGA_MAXLINE - 1u, 0u,
                  status_message[0] != '\0' ? status_message :
                  "INSERT | Esc:command | :w :q :wq :q! | Tab:4 spaces");
        cursor_cell = (int)((cursor_line - top_line + 1u) *
                            (unsigned int)VGA_MAXCOL +
                            cursor_column - horizontal);
        cursor_character = cursor_offset < text_length_value &&
                           buffer[cursor_offset] != (unsigned char)'\n' ?
                           buffer[cursor_offset] : (unsigned char)' ';
    }

    cursor_on = 1;
    vga[(unsigned int)cursor_cell] = (unsigned char)'_';
    last_cursor_toggle = timer_read_ms();
}

static int save_file(void)
{
    if (ramfs_write(file_path, buffer, text_length_value) != RAMFS_OK) {
        set_status("Save failed");
        render();
        return 0;
    }

    modified = 0;
    set_status("Saved");
    return 1;
}

static int execute_command(void)
{
    if (string_equal(command, "w")) {
        save_file();
        command_mode = 0;
        render();
        return VI_EXIT_NONE;
    }

    if (string_equal(command, "q")) {
        if (modified) {
            set_status("Unsaved changes: use q! or wq");
            command_mode = 0;
            render();
            return VI_EXIT_NONE;
        }
        active = 0;
        return VI_EXIT_DISCARD;
    }

    if (string_equal(command, "q!")) {
        active = 0;
        return VI_EXIT_DISCARD;
    }

    if (string_equal(command, "wq")) {
        if (!save_file())
            return VI_EXIT_NONE;
        active = 0;
        return VI_EXIT_SAVED;
    }

    set_status("Unknown command: use w, q, q! or wq");
    command_mode = 0;
    render();
    return VI_EXIT_NONE;
}

static void insert_bytes(unsigned char value, unsigned int count)
{
    unsigned int index;

    if (text_length_value + count > RAMFS_FILE_MAX) {
        set_status("File is full");
        return;
    }

    for (index = text_length_value; index > cursor_offset; index--)
        buffer[index + count - 1u] = buffer[index - 1u];
    for (index = 0u; index < count; index++)
        buffer[cursor_offset + index] = value;

    text_length_value += count;
    cursor_offset += count;
    modified = 1;
    status_message[0] = '\0';
}

static void backspace(void)
{
    unsigned int index;

    if (cursor_offset == 0u)
        return;

    for (index = cursor_offset - 1u; index + 1u < text_length_value; index++)
        buffer[index] = buffer[index + 1u];

    text_length_value--;
    cursor_offset--;
    modified = 1;
    status_message[0] = '\0';
}

static unsigned int current_line_start(void)
{
    unsigned int start = 0u;
    unsigned int index;

    for (index = 0u; index < cursor_offset; index++) {
        if (buffer[index] == (unsigned char)'\n')
            start = index + 1u;
    }

    return start;
}

static void move_vertical(int downward)
{
    unsigned int start = current_line_start();
    unsigned int column = cursor_offset - start;
    unsigned int target_start;
    unsigned int target_end;
    unsigned int index;

    if (downward) {
        target_start = start;
        while (target_start < text_length_value &&
               buffer[target_start] != (unsigned char)'\n')
            target_start++;
        if (target_start >= text_length_value)
            return;
        target_start++;
    } else {
        unsigned int previous_end;
        if (start == 0u)
            return;
        previous_end = start - 1u;
        target_start = 0u;
        for (index = 0u; index < previous_end; index++) {
            if (buffer[index] == (unsigned char)'\n')
                target_start = index + 1u;
        }
    }

    target_end = target_start;
    while (target_end < text_length_value &&
           buffer[target_end] != (unsigned char)'\n')
        target_end++;

    cursor_offset = target_start + column;
    if (cursor_offset > target_end)
        cursor_offset = target_end;
}

int vi_open(const char *path)
{
    ramfs_file file;
    unsigned int index;
    int status;

    if (!ramfs_exists(path)) {
        status = ramfs_create(path, 0);
        if (status != RAMFS_OK)
            return status;
    } else if (ramfs_is_dir(path)) {
        return RAMFS_ERROR;
    }

    if (ramfs_open(path, &file) != RAMFS_OK ||
        file.state != RAMFS_STATE_FILE || file.size > RAMFS_FILE_MAX)
        return RAMFS_ERROR;

    for (index = 0u; index < file.size; index++)
        buffer[index] = file.data[index];

    string_copy(file_path, path);
    text_length_value = file.size;
    cursor_offset = 0u;
    top_line = 0u;
    modified = 0;
    command_mode = 0;
    command_length = 0u;
    command[0] = '\0';
    status_message[0] = '\0';
    active = 1;
    render();
    return RAMFS_OK;
}

int vi_is_active(void)
{
    return active;
}

void vi_resume(void)
{
    if (active)
        render();
}

void vi_shutdown(void)
{
    active = 0;
    command_mode = 0;
    cursor_on = 0;
}

int vi_save_active(void)
{
    if (!active)
        return RAMFS_ERROR;
    return save_file() ? RAMFS_OK : RAMFS_ERROR;
}

int vi_handle_key(unsigned int key_type, unsigned int key_ascii)
{
    if (!active)
        return VI_EXIT_DISCARD;

    if (command_mode) {
        if (key_type == KEY_TYPE_ESCAPE) {
            command_mode = 0;
            return VI_EXIT_BACKGROUND;
        } else if (key_type == KEY_TYPE_ENTER) {
            return execute_command();
        } else if (key_type == KEY_TYPE_BACKSPACE) {
            if (command_length != 0u)
                command_length--;
        } else if (key_type == KEY_TYPE_CHAR && key_ascii >= 32u &&
                   key_ascii <= 126u && command_length < VI_COMMAND_MAX) {
            command[command_length] = (char)key_ascii;
            command_length++;
        }
        command[command_length] = '\0';
        render();
        return VI_EXIT_NONE;
    }

    if (key_type == KEY_TYPE_ESCAPE) {
        command_mode = 1;
        command_length = 0u;
        command[0] = '\0';
    } else if (key_type == KEY_TYPE_LEFT) {
        if (cursor_offset != 0u)
            cursor_offset--;
    } else if (key_type == KEY_TYPE_RIGHT) {
        if (cursor_offset < text_length_value)
            cursor_offset++;
    } else if (key_type == KEY_TYPE_UP) {
        move_vertical(0);
    } else if (key_type == KEY_TYPE_DOWN) {
        move_vertical(1);
    } else if (key_type == KEY_TYPE_BACKSPACE) {
        backspace();
    } else if (key_type == KEY_TYPE_ENTER) {
        insert_bytes((unsigned char)'\n', 1u);
    } else if (key_type == KEY_TYPE_CHAR && key_ascii == 9u) {
        insert_bytes((unsigned char)' ', 4u);
    } else if (key_type == KEY_TYPE_CHAR && key_ascii >= 32u &&
               key_ascii <= 126u) {
        insert_bytes((unsigned char)key_ascii, 1u);
    }

    render();
    return VI_EXIT_NONE;
}

void vi_tick(void)
{
    unsigned int now;

    if (!active || cursor_cell < 0)
        return;

    now = timer_read_ms();
    if (now - last_cursor_toggle < VI_BLINK_PERIOD_MS)
        return;

    last_cursor_toggle = now;
    cursor_on = !cursor_on;
    vga[(unsigned int)cursor_cell] = cursor_on ? (unsigned char)'_' :
                                               cursor_character;
}
