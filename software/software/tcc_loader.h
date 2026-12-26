#ifndef LAB12_TCC_LOADER_H
#define LAB12_TCC_LOADER_H

#define TCC_LOAD_OK        0
#define TCC_LOAD_ERROR    -1
#define TCC_LOAD_DDR      -2
#define TCC_LOAD_SIZE     -3
#define TCC_LOAD_TIMEOUT  -4
#define TCC_LOAD_OVERFLOW -5

int tcc_loader_load(unsigned int size);
int tcc_loader_save_flash(void);
int tcc_loader_restore_flash(void);
int tcc_loader_is_loaded(void);
unsigned int tcc_loader_size(void);
int tcc_loader_execute(char *arguments);

#endif
