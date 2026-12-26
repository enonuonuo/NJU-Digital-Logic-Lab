#ifndef LAB12_TERMINAL_H
#define LAB12_TERMINAL_H

void terminal_execute(char *line);

/* Complete the token at the end of the input line. Returns match count. */
unsigned int terminal_complete(char *line, unsigned int *length,
                               unsigned int *cursor, unsigned int capacity);

#endif
