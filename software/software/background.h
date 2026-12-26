#ifndef LAB12_BACKGROUND_H
#define LAB12_BACKGROUND_H

#define BG_LOAD_OK        0
#define BG_LOAD_BAD_SIZE  1
#define BG_LOAD_DDR       2
#define BG_LOAD_TIMEOUT   3
#define BG_LOAD_OVERFLOW  4
#define BG_LOAD_FORMAT    5

void background_draw(void);
int background_validate(const volatile unsigned char *data, unsigned int size);
int background_preview_selftest(void);
int background_uart_load(unsigned int size);
int background_save_flash(void);
int background_restore_flash(void);

#endif
