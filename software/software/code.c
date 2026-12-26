#include "code.h"
#include "graphics.h"
#include "ui_theme.h"
#include "keyboard.h"
#include "ramfs.h"
#include "tcc_loader.h"

static char source_path[RAMFS_PATH_MAX] = "/main.c";
static char status[64] = "N: new source; E: edit; R: run.";

static const unsigned char sample_source[] =
    "#include <stdio.h>\n"
    "\n"
    "int main(void) {\n"
    "    printf(\"Hello from TinyCC on Lab12!\\n\");\n"
    "    printf(\"RV32IM + vi + TCC\\n\");\n"
    "    return 0;\n"
    "}\n";

static void copy_path(const char *path)
{
    unsigned int index = 0u;
    while (index + 1u < RAMFS_PATH_MAX && path[index] != '\0') {
        source_path[index] = path[index];
        index++;
    }
    source_path[index] = '\0';
}

static unsigned int source_size(void)
{
    ramfs_file file;
    if (ramfs_open(source_path, &file) != RAMFS_OK ||
        file.state != RAMFS_STATE_FILE)
        return 0u;
    return file.size;
}

int code_ensure_source(void)
{
    ramfs_file file;

    if (ramfs_open(source_path, &file) != RAMFS_OK)
        return RAMFS_ERROR;
    return file.state == RAMFS_STATE_FILE ? RAMFS_OK : RAMFS_ERROR;
}

int code_new_source(void)
{
    ramfs_file file;
    int status;

    if (ramfs_open(source_path, &file) == RAMFS_OK)
        return file.state == RAMFS_STATE_FILE ? RAMFS_OK : RAMFS_ERROR;
    status = ramfs_create(source_path, 0);
    if (status != RAMFS_OK)
        return status;
    if (source_path[0] == '/' && source_path[1] == 'm' &&
        source_path[2] == 'a' && source_path[3] == 'i' &&
        source_path[4] == 'n' && source_path[5] == '.' &&
        source_path[6] == 'c' && source_path[7] == '\0')
        status = ramfs_write(source_path, sample_source,
                             (unsigned int)(sizeof(sample_source) - 1u));
    return status;
}

void code_set_source_path(const char *path)
{
    if (path != 0 && path[0] == '/')
        copy_path(path);
}

const char *code_source_path(void)
{
    return source_path;
}

void code_set_status(const char *message)
{
    unsigned int index = 0u;
    while (index + 1u < sizeof(status) && message[index] != '\0') {
        status[index] = message[index];
        index++;
    }
    status[index] = '\0';
}

void code_open(void)
{
    int ready = tcc_loader_is_loaded();
    int source_status = code_ensure_source();

    ui_draw_header("CODE", 0, UI_COLOR_TEXT);
    ui_draw_panel(48, 82, 928, 112, UI_COLOR_TEXT);
    graphics_draw_text(72, 110, source_path, UI_COLOR_TEXT, -1);
    graphics_draw_text(72, 150, "Size:", UI_COLOR_MUTED, -1);
    ui_draw_unsigned(126, 150, source_size(), UI_COLOR_TEXT);
    graphics_draw_text(208, 150, "bytes", UI_COLOR_MUTED, -1);
    graphics_draw_text(600, 150,
                       source_status == RAMFS_OK ? "Ready" : "No file; N: new",
                       UI_COLOR_MUTED, -1);

    ui_draw_panel(48, 236, 448, 180, UI_COLOR_TEXT);
    graphics_draw_text(72, 270, "EDIT", UI_COLOR_TEXT, -1);
    graphics_draw_text(72, 326, "E / Enter", UI_COLOR_MUTED, -1);
    ui_draw_panel(528, 236, 448, 180, UI_COLOR_TEXT);
    graphics_draw_text(552, 270, "BUILD + RUN", UI_COLOR_TEXT, -1);
    graphics_draw_text(552, 326, ready ? "R: TinyCC ready" : "R: TCC not loaded",
                       UI_COLOR_MUTED, -1);

    graphics_draw_text(48, 628, status, UI_COLOR_MUTED, -1);
    ui_draw_footer("N: new   E/Enter: edit   R: run   Esc", 0);
    graphics_present_full();
    graphics_set_mode(DISPLAY_MODE_GRAPHICS);
}

void code_shutdown(void)
{
    copy_path("/main.c");
    code_set_status("N: new source; E: edit; R: run.");
}

int code_handle_key(unsigned int key_type, unsigned int key_ascii)
{
    if (key_type == KEY_TYPE_CHAR &&
        (key_ascii == (unsigned int)'n' || key_ascii == (unsigned int)'N'))
        return CODE_ACTION_NEW;
    if (key_type == KEY_TYPE_ENTER ||
        (key_type == KEY_TYPE_CHAR &&
         (key_ascii == (unsigned int)'e' || key_ascii == (unsigned int)'E')))
        return CODE_ACTION_EDIT;
    if (key_type == KEY_TYPE_CHAR &&
        (key_ascii == (unsigned int)'r' || key_ascii == (unsigned int)'R'))
        return CODE_ACTION_RUN;
    return CODE_ACTION_NONE;
}
