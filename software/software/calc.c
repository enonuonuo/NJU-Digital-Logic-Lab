/***************************************************************************************
* Copyright (c) 2014-2024 Zihao Yu, Nanjing University
*
* The recursive expression-evaluation approach is derived from NEMU expr.c.
* NEMU is licensed under Mulan PSL v2.
* You can use this software according to the terms and conditions of the Mulan PSL v2.
* You may obtain a copy of Mulan PSL v2 at:
*          http://license.coscl.org.cn/MulanPSL2
*
* THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
* EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
* MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
*
* See the Mulan PSL v2 for more details.
***************************************************************************************/

#include "calc.h"
#include "trig.h"

#define CALC_MAX_DEPTH  24u
#define CALC_WHOLE_MAX  32767u

typedef struct {
    const char *current;
    unsigned int depth;
    int error;
} CalcParser;

static void skip_spaces(CalcParser *parser)
{
    while (*parser->current == ' ' || *parser->current == '\t')
        parser->current++;
}

static int is_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static void store_value(CalcParser *parser, long long value, int *result)
{
    if (value > 2147483647LL || value < -2147483648LL) {
        parser->error = CALC_ERROR_RANGE;
        return;
    }

    *result = (int)value;
}

static void parse_additive(CalcParser *parser, int *result);

static void parse_number(CalcParser *parser, int *result)
{
    unsigned int whole = 0u;
    unsigned int fraction = 0u;
    unsigned int scale = 1u;
    unsigned int digits = 0u;
    unsigned int digit;
    int has_digit = 0;

    while (is_digit(*parser->current)) {
        digit = (unsigned int)(*parser->current - '0');
        if (whole > 3276u || (whole == 3276u && digit > 7u)) {
            parser->error = CALC_ERROR_RANGE;
            return;
        }

        whole = whole * 10u + digit;
        has_digit = 1;
        parser->current++;
    }

    if (*parser->current == '.') {
        parser->current++;

        while (is_digit(*parser->current)) {
            if (digits == 4u) {
                parser->error = CALC_ERROR_RANGE;
                return;
            }

            fraction = fraction * 10u +
                       (unsigned int)(*parser->current - '0');
            scale *= 10u;
            digits++;
            has_digit = 1;
            parser->current++;
        }
    }

    if (!has_digit) {
        parser->error = CALC_ERROR_SYNTAX;
        return;
    }

    *result = (int)(whole * (unsigned int)TRIG_Q16_ONE);
    if (digits != 0u) {
        *result += (int)((fraction * (unsigned int)TRIG_Q16_ONE +
                          scale / 2u) / scale);
    }
}

static void divide_values(CalcParser *parser, int left, int right, int *result)
{
    unsigned int dividend;
    unsigned int divisor;
    unsigned int whole;
    unsigned int remainder;
    unsigned int fraction = 0u;
    unsigned int index;
    long long value;
    int negative;

    if (right == 0) {
        parser->error = CALC_ERROR_DIV_ZERO;
        return;
    }

    negative = (left < 0) != (right < 0);
    dividend = left < 0 ? 0u - (unsigned int)left : (unsigned int)left;
    divisor = right < 0 ? 0u - (unsigned int)right : (unsigned int)right;
    whole = dividend / divisor;
    remainder = dividend % divisor;

    // Expand the remaining 16 fractional bits without 64-bit division.
    for (index = 0; index < 16u; index++) {
        remainder <<= 1;
        fraction <<= 1;
        if (remainder >= divisor) {
            remainder -= divisor;
            fraction |= 1u;
        }
    }

    value = (long long)whole * TRIG_Q16_ONE + fraction;
    store_value(parser, negative ? -value : value, result);
}

static int function_at(const char *text, const char *name)
{
    return text[0] == name[0] && text[1] == name[1] && text[2] == name[2];
}

static void apply_function(CalcParser *parser, int function, int *result)
{
    int sine;
    int cosine;

    if (function == 1) {
        *result = trig_sin(*result);
    } else if (function == 2) {
        *result = trig_cos(*result);
    } else {
        sine = trig_sin(*result);
        cosine = trig_cos(*result);

        if (cosine == 0) {
            parser->error = CALC_ERROR_DIV_ZERO;
            return;
        }

        divide_values(parser, sine, cosine, result);
    }
}

static void parse_primary(CalcParser *parser, int *result)
{
    int function = 0;

    skip_spaces(parser);

    if (function_at(parser->current, "sin"))
        function = 1;
    else if (function_at(parser->current, "cos"))
        function = 2;
    else if (function_at(parser->current, "tan"))
        function = 3;

    if (function != 0) {
        parser->current += 3;
        skip_spaces(parser);
    }

    if (*parser->current == '(') {
        parser->current++;
        parser->depth++;

        if (parser->depth > CALC_MAX_DEPTH) {
            parser->error = CALC_ERROR_DEPTH;
            return;
        }

        parse_additive(parser, result);
        if (parser->error != CALC_OK)
            return;

        skip_spaces(parser);
        if (*parser->current != ')') {
            parser->error = CALC_ERROR_SYNTAX;
            return;
        }

        parser->current++;
        parser->depth--;

        if (function != 0)
            apply_function(parser, function, result);
        return;
    }

    if (function != 0) {
        /* Shell-friendly shorthand: "calc sin 30" needs no parentheses. */
        parse_number(parser, result);
        if (parser->error == CALC_OK)
            apply_function(parser, function, result);
        return;
    }

    parse_number(parser, result);
}

static void parse_unary(CalcParser *parser, int *result)
{
    skip_spaces(parser);

    if (*parser->current == '+') {
        parser->current++;
        parse_unary(parser, result);
        return;
    }

    if (*parser->current == '-') {
        parser->current++;
        parse_unary(parser, result);
        if (parser->error == CALC_OK)
            store_value(parser, -(long long)*result, result);
        return;
    }

    parse_primary(parser, result);
}

static void parse_multiplicative(CalcParser *parser, int *result)
{
    int right;
    char operation;

    parse_unary(parser, result);

    while (parser->error == CALC_OK) {
        skip_spaces(parser);
        operation = *parser->current;

        if (operation != '*' && operation != '/')
            return;

        parser->current++;
        parse_unary(parser, &right);
        if (parser->error != CALC_OK)
            return;

        if (operation == '*') {
            store_value(parser,
                        ((long long)*result * right) / TRIG_Q16_ONE,
                        result);
        } else {
            if (right == 0) {
                parser->error = CALC_ERROR_DIV_ZERO;
                return;
            }

            divide_values(parser, *result, right, result);
        }
    }
}

static void parse_additive(CalcParser *parser, int *result)
{
    int right;
    char operation;

    parse_multiplicative(parser, result);

    while (parser->error == CALC_OK) {
        skip_spaces(parser);
        operation = *parser->current;

        if (operation != '+' && operation != '-')
            return;

        parser->current++;
        parse_multiplicative(parser, &right);
        if (parser->error != CALC_OK)
            return;

        if (operation == '+')
            store_value(parser, (long long)*result + right, result);
        else
            store_value(parser, (long long)*result - right, result);
    }
}

int calc_eval(const char *expression, int *result_q16)
{
    CalcParser parser;
    int value = 0;

    parser.current = expression;
    parser.depth = 0u;
    parser.error = CALC_OK;

    skip_spaces(&parser);
    if (*parser.current == '\0')
        return CALC_ERROR_SYNTAX;

    parse_additive(&parser, &value);
    if (parser.error != CALC_OK)
        return parser.error;

    skip_spaces(&parser);
    if (*parser.current != '\0')
        return CALC_ERROR_SYNTAX;

    *result_q16 = value;
    return CALC_OK;
}

int calc_selftest(void)
{
    static const struct {
        const char *expression;
        int status;
        int result;
    } tests[] = {
        {"12*(3+4)", CALC_OK, 84 * TRIG_Q16_ONE},
        {"-7/2", CALC_OK, -229376},
        {".5+1.25", CALC_OK, 114688},
        {"sin(30)", CALC_OK, 32768},
        {"cos(60)", CALC_OK, 32768},
        {"tan(45)", CALC_OK, 65536},
        {"sin 30", CALC_OK, 32768},
        {"cos 60", CALC_OK, 32768},
        {"tan 45", CALC_OK, 65536},
        {"sin(30)+cos(60)", CALC_OK, 65536},
        {"2*sin(30)", CALC_OK, 65536},
        {"sin(cos(0)*90)", CALC_OK, 65536},
        {"tan(60)", CALC_OK, 113512},
        {"cos(90)", CALC_OK, 0},
        {"tan(90)", CALC_ERROR_DIV_ZERO, 0},
        {"1/0", CALC_ERROR_DIV_ZERO, 0},
        {"sin(30", CALC_ERROR_SYNTAX, 0},
        {"32768", CALC_ERROR_RANGE, 0},
        {"1/3", CALC_OK, 21845},
        {"1.5*2", CALC_OK, 196608},
        {"-(2+3)*4", CALC_OK, -20 * TRIG_Q16_ONE}
    };
    unsigned int index;
    int result = 0;
    int status;

    for (index = 0; index < sizeof(tests) / sizeof(tests[0]); index++) {
        status = calc_eval(tests[index].expression, &result);
        if (status != tests[index].status ||
            (status == CALC_OK && result != tests[index].result))
            return (int)(index + 1u);
    }

    return 0;
}

void calc_format_result(int value_q16, char *text)
{
    char whole_digits[10];
    char fraction_digits[4];
    unsigned int whole_count = 0u;
    unsigned int fraction_count = 4u;
    unsigned int magnitude;
    unsigned int fraction;
    unsigned int index;

    if (value_q16 < 0) {
        *text++ = '-';
        magnitude = 0u - (unsigned int)value_q16;
    } else {
        magnitude = (unsigned int)value_q16;
    }

    fraction = ((magnitude & 0xffffu) * 10000u) >> 16;
    magnitude >>= 16;

    if (magnitude == 0u) {
        *text++ = '0';
    } else {
        while (magnitude != 0u) {
            whole_digits[whole_count] = (char)('0' + magnitude % 10u);
            whole_count++;
            magnitude /= 10u;
        }

        while (whole_count != 0u) {
            whole_count--;
            *text++ = whole_digits[whole_count];
        }
    }

    if (fraction == 0u) {
        *text = '\0';
        return;
    }

    for (index = 0; index < 4u; index++) {
        fraction_digits[index] = (char)('0' + (fraction / 1000u) % 10u);
        fraction = (fraction % 1000u) * 10u;
    }

    while (fraction_count > 1u && fraction_digits[fraction_count - 1u] == '0')
        fraction_count--;

    *text++ = '.';
    for (index = 0; index < fraction_count; index++)
        *text++ = fraction_digits[index];
    *text = '\0';
}
