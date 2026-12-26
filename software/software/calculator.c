#include "calculator.h"
#include "calc.h"
#include "graphics.h"
#include "ui_theme.h"
#include "keyboard.h"
#include "timer.h"

#define CALC_INPUT_SIZE       64u
#define CALC_INPUT_COLUMNS    64u
#define CALC_INPUT_X          64
#define CALC_INPUT_Y          150
#define CALC_RESULT_X         64
#define CALC_RESULT_Y         330
#define CURSOR_BLINK_TIME_MS  500u

static char expression[CALC_INPUT_SIZE + 1u];
static unsigned int expression_length;
static unsigned int expression_cursor;
static int cursor_visible;
static unsigned int cursor_last_toggle;
static int calculator_initialized;
static int result_valid;
static int last_result_status;
static int last_result_value;

static void draw_cursor(void)
{
    unsigned int row = expression_cursor / CALC_INPUT_COLUMNS;
    unsigned int column = expression_cursor % CALC_INPUT_COLUMNS;
    int x = CALC_INPUT_X + (int)column * 9;
    int y = CALC_INPUT_Y + (int)row * 18;

    if (expression_cursor > CALC_INPUT_SIZE)
        return;

    if (cursor_visible) {
        graphics_draw_char(x, y, '_', UI_COLOR_TEXT, UI_COLOR_BG);
    } else if (expression_cursor < expression_length) {
        graphics_draw_char(x, y,
                           (unsigned char)expression[expression_cursor],
                           UI_COLOR_TEXT, UI_COLOR_BG);
    } else {
        graphics_rect(x, y, 9, 16, UI_COLOR_BG);
    }
}

static void reset_cursor(void)
{
    cursor_visible = 1;
    cursor_last_toggle = timer_read_ms();
    draw_cursor();
}

static void draw_input(void)
{
    unsigned int index;

    graphics_rect(56, 138, 896, 56, UI_COLOR_BG);

    for (index = 0; index < expression_length; index++) {
        unsigned int row = index / CALC_INPUT_COLUMNS;
        unsigned int column = index % CALC_INPUT_COLUMNS;

        graphics_draw_char(CALC_INPUT_X + (int)column * 9,
                           CALC_INPUT_Y + (int)row * 18,
                           (unsigned char)expression[index],
                           UI_COLOR_TEXT, UI_COLOR_BG);
    }

    draw_cursor();
}

static void clear_result_area(void)
{
    graphics_rect(56, 312, 912, 76, UI_COLOR_BG);
}

static void show_message(const char *message)
{
    result_valid = 0;
    clear_result_area();
    graphics_draw_text(CALC_RESULT_X, CALC_RESULT_Y, message,
                       UI_COLOR_YELLOW, UI_COLOR_BG);
}

static void show_result(int status, int result)
{
    char result_text[16];

    result_valid = 1;
    last_result_status = status;
    last_result_value = result;
    clear_result_area();

    switch (status) {
        case CALC_OK:
            calc_format_result(result, result_text);
            graphics_draw_text(CALC_RESULT_X, CALC_RESULT_Y, "Result:",
                               UI_COLOR_TEXT, UI_COLOR_BG);
            graphics_draw_text(CALC_RESULT_X + 88, CALC_RESULT_Y, result_text,
                               UI_COLOR_GREEN, UI_COLOR_BG);
            break;
        case CALC_ERROR_DIV_ZERO:
            graphics_draw_text(CALC_RESULT_X, CALC_RESULT_Y, "Divide by zero",
                               UI_COLOR_YELLOW, UI_COLOR_BG);
            break;
        case CALC_ERROR_RANGE:
            graphics_draw_text(CALC_RESULT_X, CALC_RESULT_Y, "Number out of range",
                               UI_COLOR_YELLOW, UI_COLOR_BG);
            break;
        case CALC_ERROR_DEPTH:
            graphics_draw_text(CALC_RESULT_X, CALC_RESULT_Y, "Expression too complex",
                               UI_COLOR_YELLOW, UI_COLOR_BG);
            break;
        default:
            graphics_draw_text(CALC_RESULT_X, CALC_RESULT_Y, "Invalid expression",
                               UI_COLOR_YELLOW, UI_COLOR_BG);
            break;
    }
}

static void move_cursor(unsigned int new_position)
{
    if (new_position > expression_length)
        return;

    expression_cursor = new_position;
    draw_input();
    reset_cursor();
    graphics_present();
}

void calculator_open(void)
{
    if (!calculator_initialized) {
        expression_length = 0u;
        expression_cursor = 0u;
        expression[0] = '\0';
        result_valid = 0;
        calculator_initialized = 1;
    }
    cursor_visible = 1;
    cursor_last_toggle = timer_read_ms();

    ui_draw_header("CALCULATOR", "FIXED POINT / TRIGONOMETRY", UI_COLOR_ORANGE);

    ui_draw_panel(40, 82, 944, 172, UI_COLOR_ORANGE);
    ui_draw_tag(64, 102, "EXPRESSION", UI_COLOR_ORANGE);
    draw_input();

    ui_draw_panel(40, 280, 944, 132, UI_COLOR_ACCENT);
    if (result_valid)
        show_result(last_result_status, last_result_value);
    else
        show_message("Ready - enter an expression");

    ui_draw_footer("Enter: calculate   Shift+C: clear   Arrows: move   sin/cos/tan: degrees   Esc",
                   0);
    graphics_present_full();
    graphics_set_mode(DISPLAY_MODE_GRAPHICS);
}

void calculator_shutdown(void)
{
    calculator_initialized = 0;
    expression_length = 0u;
    expression_cursor = 0u;
    expression[0] = '\0';
    result_valid = 0;
}

void calculator_tick(void)
{
    unsigned int now = timer_read_ms();

    if (now - cursor_last_toggle < CURSOR_BLINK_TIME_MS)
        return;

    cursor_last_toggle = now;
    cursor_visible = !cursor_visible;
    draw_cursor();
    graphics_present();
}

void calculator_handle_key(unsigned int key_type, unsigned int key_ascii)
{
    unsigned int index;

    if (key_type == KEY_TYPE_LEFT) {
        if (expression_cursor != 0u)
            move_cursor(expression_cursor - 1u);
        return;
    }

    if (key_type == KEY_TYPE_RIGHT) {
        if (expression_cursor < expression_length)
            move_cursor(expression_cursor + 1u);
        return;
    }

    if (key_type == KEY_TYPE_UP) {
        if (expression_cursor >= CALC_INPUT_COLUMNS)
            move_cursor(expression_cursor - CALC_INPUT_COLUMNS);
        return;
    }

    if (key_type == KEY_TYPE_DOWN) {
        if (expression_cursor + CALC_INPUT_COLUMNS <= expression_length)
            move_cursor(expression_cursor + CALC_INPUT_COLUMNS);
        return;
    }

    if (key_type == KEY_TYPE_ENTER) {
        int result = 0;
        int status;

        expression[expression_length] = '\0';
        status = calc_eval(expression, &result);
        show_result(status, result);
        reset_cursor();
        graphics_present();
        return;
    }

    if (key_type == KEY_TYPE_BACKSPACE) {
        if (expression_cursor != 0u) {
            for (index = expression_cursor - 1u;
                 index + 1u < expression_length; index++)
                expression[index] = expression[index + 1u];

            expression_length--;
            expression_cursor--;
            expression[expression_length] = '\0';
            draw_input();
            show_message("Ready");
            reset_cursor();
            graphics_present();
        }
        return;
    }

    if (key_type == KEY_TYPE_CHAR && key_ascii == (unsigned int)'C') {
        expression_length = 0u;
        expression_cursor = 0u;
        expression[0] = '\0';
        draw_input();
        show_message("Ready");
        reset_cursor();
        graphics_present();
        return;
    }

    if (key_type == KEY_TYPE_CHAR && key_ascii >= 32u &&
        key_ascii <= 126u && expression_length < CALC_INPUT_SIZE) {
        for (index = expression_length; index > expression_cursor; index--)
            expression[index] = expression[index - 1u];

        expression[expression_cursor] = (char)key_ascii;
        expression_length++;
        expression_cursor++;
        expression[expression_length] = '\0';
        draw_input();
        show_message("Ready");
        reset_cursor();
        graphics_present();
    }
}
