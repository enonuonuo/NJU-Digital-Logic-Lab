#ifndef LAB12_CALC_H
#define CALC_H

#define CALC_OK               0
#define CALC_ERROR_SYNTAX     1
#define CALC_ERROR_DIV_ZERO   2
#define CALC_ERROR_RANGE      3
#define CALC_ERROR_DEPTH      4

/* Evaluate an expression using signed Q16.16 fixed-point values. */
int calc_eval(const char *expression, int *result_q16);

/* Format without libc, trimming trailing zeros.  Buffer needs 16 bytes. */
void calc_format_result(int value_q16, char *text);

/* Returns zero on success, otherwise a one-based failing test number. */
int calc_selftest(void);

#endif
