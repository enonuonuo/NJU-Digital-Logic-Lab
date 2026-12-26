#ifndef LAB12_VI_H
#define LAB12_VI_H

#define VI_EXIT_NONE       0
#define VI_EXIT_DISCARD    1
#define VI_EXIT_SAVED      2
#define VI_EXIT_BACKGROUND 3

int vi_open(const char *path);
int vi_is_active(void);
void vi_resume(void);
void vi_shutdown(void);
int vi_save_active(void);
int vi_handle_key(unsigned int key_type, unsigned int key_ascii);
void vi_tick(void);

#endif
