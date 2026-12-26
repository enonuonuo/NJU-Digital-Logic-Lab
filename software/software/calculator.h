#ifndef LAB12_CALCULATOR_H
#define LAB12_CALCULATOR_H

void calculator_open(void);
void calculator_shutdown(void);
void calculator_tick(void);
void calculator_handle_key(unsigned int key_type, unsigned int key_ascii);

#endif
