#include "sys.h"
#include "keyboard.h"
#include "terminal.h"
#include "graphics.h"
#include "desktop.h"
#include "music.h"
#include "video.h"
#include "calculator.h"
#include "code.h"
#include "vi.h"
#include "ramfs.h"
#include "tcc_loader.h"
#include "file_manager.h"
#include "uart_stream.h"
#include "tasks.h"
#include "background.h"
#include "persistence.h"

#define COMMAND_BUFFER_SIZE  70u
#define COMMAND_PROMPT_WIDTH 2u
#define COMMAND_FIRST_ROW    (VGA_MAXCOL - COMMAND_PROMPT_WIDTH)
#define UI_MODE_DESKTOP      0
#define UI_MODE_TERMINAL     1
#define UI_MODE_MUSIC        2
#define UI_MODE_VIDEO        3
#define UI_MODE_CALCULATOR   4
#define UI_MODE_EDITOR       5
#define UI_MODE_FILES        6
#define UI_MODE_CODE         7
#define UI_MODE_CODE_EDITOR  8
#define UI_MODE_CODE_OUTPUT  9

static char command_buffer[COMMAND_BUFFER_SIZE];
static char uart_command_buffer[COMMAND_BUFFER_SIZE];
static unsigned int line_length;
static unsigned int line_cursor;
static unsigned int uart_line_length;
static int ui_mode = UI_MODE_DESKTOP;
static int terminal_initialized;
static int terminal_input_active;
static task_id editor_owner = TASK_TERMINAL;

extern unsigned char _bss_start[];
extern unsigned char _stack_top[];

int main(void);
static void activate_task(task_id id);

static void clear_bss(void)
{
    volatile unsigned char *position = _bss_start;

    while (position < _stack_top) {
        *position = 0u;
        position++;
    }
}

/* The CPU always fetches from address zero after reset.  Keep a pure assembly
   entry in the linker's first input section so no C prologue can run before
   the stack pointer has been initialized. */
__asm__(
    ".section bootentry,\"ax\",@progbits\n"
    ".global entry\n"
    ".type entry, @function\n"
    "entry:\n"
    "lui sp, 0x00120\n"
    "addi sp, sp, -4\n"
    "jal ra, main\n"
    "1: jal zero, 1b\n"
    ".size entry, .-entry\n"
    ".text\n"
);

static task_id task_for_mode(int mode)
{
    if (mode == UI_MODE_TERMINAL || mode == UI_MODE_EDITOR)
        return TASK_TERMINAL;
    if (mode == UI_MODE_MUSIC)
        return TASK_MUSIC;
    if (mode == UI_MODE_VIDEO)
        return TASK_VIDEO;
    if (mode == UI_MODE_CALCULATOR)
        return TASK_CALCULATOR;
    if (mode == UI_MODE_CODE || mode == UI_MODE_CODE_EDITOR ||
        mode == UI_MODE_CODE_OUTPUT)
        return TASK_CODE;
    return TASK_FILES;
}

static void terminal_begin_input(void)
{
    vga_input_begin();
    terminal_input_active = 1;
}

static void terminal_finish_input(void)
{
    if (terminal_input_active)
        vga_input_finish();
    terminal_input_active = 0;
}

static void open_terminal_new(const char *message)
{
    vga_init();
    line_length = 0u;
    line_cursor = 0u;
    terminal_initialized = 1;
    if (message != 0)
        putstr(message);
    putstr("> ");
    graphics_set_mode(DISPLAY_MODE_TEXT);
    terminal_begin_input();
}

static void resume_terminal(void)
{
    if (vi_is_active() && editor_owner == TASK_TERMINAL) {
        ui_mode = UI_MODE_EDITOR;
        vi_resume();
    } else {
        graphics_set_mode(DISPLAY_MODE_TEXT);
        if (terminal_input_active)
            vga_input_update(command_buffer, line_length, line_cursor);
        else
            terminal_begin_input();
    }
    graphics_set_mode(DISPLAY_MODE_TEXT);
}

static void suspend_current_application(void)
{
    if (ui_mode == UI_MODE_MUSIC) {
        /* Audio is a background service; only its visible UI is suspended. */
        music_close();
    } else if (ui_mode == UI_MODE_VIDEO) {
        /* Preserve clip, frame and timing state, but do not render off-screen. */
        video_close();
    } else if (ui_mode == UI_MODE_TERMINAL) {
        /* Keep vga_input's start position and the main input buffer intact. */
        vga_cursor_hide();
    } else if (ui_mode == UI_MODE_EDITOR || ui_mode == UI_MODE_CODE_EDITOR) {
        /* vi_resume() redraws the retained editor state when selected again. */
        vga_cursor_hide();
    }
}

static void return_to_desktop(void)
{
    if (ui_mode != UI_MODE_DESKTOP)
        suspend_current_application();
    tasks_background_all();
    ui_mode = UI_MODE_DESKTOP;
    desktop_open();
}

static void open_text_file(const char *path)
{
    char command[COMMAND_BUFFER_SIZE];
    unsigned int position = 0u;

    command[position++] = 'c';
    command[position++] = 'a';
    command[position++] = 't';
    command[position++] = ' ';
    while (*path != '\0' && position + 1u < COMMAND_BUFFER_SIZE) {
        command[position] = *path;
        position++;
        path++;
    }
    command[position] = '\0';

    open_terminal_new(0);
    terminal_finish_input();
    terminal_execute(command);
    putstr("> ");
    terminal_begin_input();
}

static void show_code_workspace(const char *message)
{
    ui_mode = UI_MODE_CODE;
    graphics_use_buffer_pair(GFX_APP_BUFFER0_OFFSET, GFX_APP_BUFFER1_OFFSET);
    if (message != 0)
        code_set_status(message);
    code_open();
}

static void open_code_editor(void)
{
    int status = code_ensure_source();

    if (status != RAMFS_OK) {
        show_code_workspace("No RAMFS source. Press N to create one.");
        return;
    }
    if (vi_is_active() && editor_owner != TASK_CODE) {
        show_code_workspace("Finish the Terminal vi session before editing here.");
        return;
    }

    terminal_finish_input();
    editor_owner = TASK_CODE;
    ui_mode = UI_MODE_CODE_EDITOR;
    graphics_set_mode(DISPLAY_MODE_TEXT);
    if (vi_is_active())
        vi_resume();
    else if (vi_open(code_source_path()) != RAMFS_OK) {
        show_code_workspace("vi: unable to open the selected source file.");
    }
}

static void run_code_source(void)
{
    char arguments[RAMFS_PATH_MAX + 8u];
    unsigned int position = 0u;
    unsigned int index = 0u;
    const char *path = code_source_path();
    const char *prefix = "-run ";
    int status;

    /* Compile only the saved RAMFS file.  In particular, do not call
       vi_save_active() here: Build + Run must never save the editor implicitly. */
    if (code_ensure_source() != RAMFS_OK) {
        show_code_workspace("Source file is unavailable; compilation cancelled.");
        return;
    }

    terminal_finish_input();
    ui_mode = UI_MODE_CODE_OUTPUT;
    graphics_set_mode(DISPLAY_MODE_TEXT);
    vga_init();
    putstr("CODE STUDIO / TinyCC\n");
    putstr("============================================================\n");
    putstr("Source: ");
    putstr(path);
    putstr("\nCommand: tcc -run ");
    putstr(path);
    putstr("\n------------------------------------------------------------\n");

    while (prefix[position] != '\0') {
        arguments[position] = prefix[position];
        position++;
    }
    while (path[index] != '\0' && position + 1u < sizeof(arguments)) {
        arguments[position++] = path[index++];
    }
    arguments[position] = '\0';

    status = tcc_loader_execute(arguments);
    putstr("\n------------------------------------------------------------\n");
    putstr("Process exit status: ");
    putint(status);
    putstr("\nEnter: Code workspace   R: run again   Esc: desktop\n");
}

static void activate_task(task_id id)
{
    if (id < 0 || id >= TASK_COUNT)
        return;

    if (ui_mode != UI_MODE_DESKTOP && task_for_mode(ui_mode) != id)
        suspend_current_application();

    /* Finish any old transfer before either resuming Video or letting another
       application reuse the shared application frame buffers. */
    video_release_graphics();

    tasks_activate(id);
    if (id == TASK_TERMINAL) {
        if (!terminal_initialized)
            open_terminal_new(0);
        else
            resume_terminal();
        if (!vi_is_active())
            ui_mode = UI_MODE_TERMINAL;
    } else if (id == TASK_MUSIC) {
        ui_mode = UI_MODE_MUSIC;
        graphics_use_buffer_pair(GFX_APP_BUFFER0_OFFSET, GFX_APP_BUFFER1_OFFSET);
        music_open();
    } else if (id == TASK_VIDEO) {
        ui_mode = UI_MODE_VIDEO;
        graphics_use_buffer_pair(GFX_APP_BUFFER0_OFFSET, GFX_APP_BUFFER1_OFFSET);
        video_open();
    } else if (id == TASK_CALCULATOR) {
        ui_mode = UI_MODE_CALCULATOR;
        graphics_use_buffer_pair(GFX_APP_BUFFER0_OFFSET, GFX_APP_BUFFER1_OFFSET);
        calculator_open();
    } else if (id == TASK_FILES) {
        ui_mode = UI_MODE_FILES;
        graphics_use_buffer_pair(GFX_APP_BUFFER0_OFFSET, GFX_APP_BUFFER1_OFFSET);
        file_manager_open();
    } else if (id == TASK_CODE) {
        show_code_workspace(0);
    }
}

static void close_task(task_id id)
{
    if (id == TASK_MUSIC) {
        music_shutdown();
    } else if (id == TASK_VIDEO) {
        video_shutdown();
    } else if (id == TASK_TERMINAL) {
        terminal_finish_input();
        if (editor_owner == TASK_TERMINAL)
            vi_shutdown();
        terminal_initialized = 0;
        line_length = 0u;
        line_cursor = 0u;
    } else if (id == TASK_CALCULATOR) {
        calculator_shutdown();
    } else if (id == TASK_FILES) {
        file_manager_shutdown();
    } else if (id == TASK_CODE) {
        if (editor_owner == TASK_CODE)
            vi_shutdown();
        code_shutdown();
    }
    tasks_close(id);
    desktop_open();
}

static void finish_terminal_command(void)
{
    if (vi_is_active()) {
        editor_owner = TASK_TERMINAL;
        ui_mode = UI_MODE_EDITOR;
        terminal_input_active = 0;
    } else {
        putstr("> ");
        terminal_begin_input();
    }
}

static void handle_uart_stream(void)
{
    unsigned char uart_ch;

    while (uart_stream_read(&uart_ch)) {
        if (uart_ch == (unsigned char)'\n' || uart_ch == (unsigned char)'\r') {
            if (uart_line_length == 0u)
                continue;
            uart_command_buffer[uart_line_length] = '\0';
            uart_line_length = 0u;
            terminal_finish_input();
            putstr("\nUART> ");
            putstr(uart_command_buffer);
            putch('\n');
            terminal_execute(uart_command_buffer);
            line_length = 0u;
            line_cursor = 0u;
            finish_terminal_command();
            break;
        }
        if (uart_ch >= 32u && uart_ch <= 126u &&
            uart_line_length < COMMAND_BUFFER_SIZE - 1u) {
            uart_command_buffer[uart_line_length] = (char)uart_ch;
            uart_line_length++;
        }
    }
}

static void terminal_handle_key(unsigned int key_type, unsigned int key_ascii)
{
    unsigned int index;

    if (key_type == KEY_TYPE_ESCAPE) {
        return_to_desktop();
    } else if (key_type == KEY_TYPE_LEFT) {
        if (line_cursor != 0u) {
            line_cursor--;
            vga_input_update(command_buffer, line_length, line_cursor);
        }
    } else if (key_type == KEY_TYPE_RIGHT) {
        if (line_cursor < line_length) {
            line_cursor++;
            vga_input_update(command_buffer, line_length, line_cursor);
        }
    } else if (key_type == KEY_TYPE_UP) {
        if (line_cursor >= COMMAND_FIRST_ROW) {
            if (line_cursor >= VGA_MAXCOL)
                line_cursor -= VGA_MAXCOL;
            else
                line_cursor = 0u;
            vga_input_update(command_buffer, line_length, line_cursor);
        }
    } else if (key_type == KEY_TYPE_DOWN) {
        if (line_cursor < COMMAND_FIRST_ROW && line_length >= COMMAND_FIRST_ROW) {
            line_cursor += VGA_MAXCOL;
            if (line_cursor > line_length)
                line_cursor = line_length;
            vga_input_update(command_buffer, line_length, line_cursor);
        }
    } else if (key_type == KEY_TYPE_CHAR && key_ascii == 9u) {
        if (line_cursor == line_length) {
            terminal_complete(command_buffer, &line_length, &line_cursor,
                              COMMAND_BUFFER_SIZE);
            vga_input_update(command_buffer, line_length, line_cursor);
        }
    } else if (key_type == KEY_TYPE_CHAR) {
        if (key_ascii >= 32u && key_ascii <= 126u &&
            line_length < COMMAND_BUFFER_SIZE - 1u) {
            for (index = line_length; index > line_cursor; index--)
                command_buffer[index] = command_buffer[index - 1u];
            command_buffer[line_cursor] = (char)key_ascii;
            line_length++;
            line_cursor++;
            vga_input_update(command_buffer, line_length, line_cursor);
        }
    } else if (key_type == KEY_TYPE_ENTER) {
        vga_input_update(command_buffer, line_length, line_length);
        terminal_finish_input();
        putch('\n');
        command_buffer[line_length] = '\0';
        terminal_execute(command_buffer);
        line_length = 0u;
        line_cursor = 0u;
        finish_terminal_command();
    } else if (key_type == KEY_TYPE_BACKSPACE) {
        if (line_cursor != 0u) {
            for (index = line_cursor - 1u;
                 index + 1u < line_length; index++)
                command_buffer[index] = command_buffer[index + 1u];
            line_length--;
            line_cursor--;
            vga_input_update(command_buffer, line_length, line_cursor);
        }
    }
}

int main(void)
{
    unsigned int key_type;
    unsigned int key_ascii;
    int action;

    /* UART updates do not pass through a C runtime, so clear BSS explicitly. */
    clear_bss();
    tasks_init();
    music_init();

    persistence_restore_all();
    desktop_open();

    while (1) {
        /* This is the background scheduler's audio service.  It runs in every
           UI mode, including while another application owns the screen. */
        music_tick();
        if (music_is_playing())
            tasks_mark_background(TASK_MUSIC);

        /* Automatic PC upload: UART 'u' enables stream mode, then the host
           sends one ASCII command line before any binary payload. */
        if (ui_mode != UI_MODE_EDITOR && ui_mode != UI_MODE_CODE_EDITOR &&
            uart_stream_pending() != 0u) {
            if (ui_mode != UI_MODE_TERMINAL)
                activate_task(TASK_TERMINAL);
            handle_uart_stream();
        }

        /* Only the foreground application updates its visible interface. */
        if (ui_mode == UI_MODE_VIDEO)
            video_tick();
        else if (ui_mode == UI_MODE_DESKTOP)
            desktop_tick();
        else if (ui_mode == UI_MODE_TERMINAL)
            vga_cursor_tick();
        else if (ui_mode == UI_MODE_CALCULATOR)
            calculator_tick();
        else if (ui_mode == UI_MODE_EDITOR || ui_mode == UI_MODE_CODE_EDITOR)
            vi_tick();

        /* Do not consume a Video key while its DMA frame still owns both
           buffers.  The hardware FIFO retains the event, including Escape,
           until video_handle_key can apply it without losing the frame. */
        if (ui_mode == UI_MODE_VIDEO && !video_input_ready())
            continue;
        if (!keyboard_read_event(&key_type, &key_ascii))
            continue;

        if (ui_mode == UI_MODE_DESKTOP) {
            action = desktop_handle_key(key_type, key_ascii);
            if (action >= DESKTOP_ACTION_TERMINAL && action <= DESKTOP_ACTION_CODE)
                activate_task((task_id)(action - DESKTOP_ACTION_TERMINAL));
            else if (action == DESKTOP_ACTION_CLOSE)
                close_task(desktop_selected_task());
            continue;
        }

        if (ui_mode == UI_MODE_FILES) {
            if (key_type == KEY_TYPE_ESCAPE) {
                return_to_desktop();
            } else {
                action = file_manager_handle_key(key_type, key_ascii);
                if (action == FM_ACTION_MUSIC)
                    activate_task(TASK_MUSIC);
                else if (action == FM_ACTION_VIDEO)
                    activate_task(TASK_VIDEO);
                else if (action == FM_ACTION_CODE) {
                    code_set_source_path(file_manager_selected_path());
                    activate_task(TASK_CODE);
                    open_code_editor();
                }
                else if (action == FM_ACTION_TEXT) {
                    if (vi_is_active()) {
                        /* Terminal and vi share one task.  Resume an unfinished
                           edit instead of destroying it to open another file. */
                        activate_task(TASK_TERMINAL);
                    } else {
                        activate_task(TASK_TERMINAL);
                        open_text_file(file_manager_selected_path());
                    }
                }
            }
            continue;
        }

        if (ui_mode == UI_MODE_CODE) {
            if (key_type == KEY_TYPE_ESCAPE) {
                return_to_desktop();
            } else {
                action = code_handle_key(key_type, key_ascii);
                if (action == CODE_ACTION_EDIT)
                    open_code_editor();
                else if (action == CODE_ACTION_RUN)
                    run_code_source();
                else if (action == CODE_ACTION_NEW)
                    show_code_workspace(code_new_source() == RAMFS_OK ?
                                        "Source created. E: edit; R: run." :
                                        "Cannot create the selected source file.");
            }
            continue;
        }

        if (ui_mode == UI_MODE_CODE_EDITOR) {
            action = vi_handle_key(key_type, key_ascii);
            if (action == VI_EXIT_BACKGROUND)
                return_to_desktop();
            else if (action != VI_EXIT_NONE)
                show_code_workspace(action == VI_EXIT_SAVED ?
                                    "Saved. Press R to build and run." :
                                    "Editor closed. The previous saved file is retained.");
            continue;
        }

        if (ui_mode == UI_MODE_CODE_OUTPUT) {
            if (key_type == KEY_TYPE_ESCAPE)
                return_to_desktop();
            else if (key_type == KEY_TYPE_ENTER || key_type == KEY_TYPE_BACKSPACE)
                show_code_workspace("Build finished. Edit again or press R to rerun.");
            else if (key_type == KEY_TYPE_CHAR &&
                     (key_ascii == (unsigned int)'r' ||
                      key_ascii == (unsigned int)'R'))
                run_code_source();
            continue;
        }

        if (ui_mode == UI_MODE_EDITOR) {
            action = vi_handle_key(key_type, key_ascii);
            if (action == VI_EXIT_BACKGROUND) {
                return_to_desktop();
            } else if (action != VI_EXIT_NONE) {
                ui_mode = UI_MODE_TERMINAL;
                open_terminal_new(action == VI_EXIT_SAVED ?
                                  "vi: file saved.\n" : "vi: editor closed.\n");
            }
            continue;
        }

        if (ui_mode == UI_MODE_VIDEO) {
            if (key_type == KEY_TYPE_ESCAPE)
                return_to_desktop();
            else
                video_handle_key(key_type, key_ascii);
            continue;
        }

        if (ui_mode == UI_MODE_MUSIC) {
            if (key_type == KEY_TYPE_ESCAPE)
                return_to_desktop();
            else
                music_handle_key(key_type, key_ascii);
            continue;
        }

        if (ui_mode == UI_MODE_CALCULATOR) {
            if (key_type == KEY_TYPE_ESCAPE)
                return_to_desktop();
            else
                calculator_handle_key(key_type, key_ascii);
            continue;
        }

        terminal_handle_key(key_type, key_ascii);
    }
}
