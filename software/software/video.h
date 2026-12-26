#ifndef LAB12_VIDEO_H
#define LAB12_VIDEO_H

#define VIDEO_LOAD_OK          0
#define VIDEO_LOAD_BAD_SIZE    1
#define VIDEO_LOAD_DDR         2
#define VIDEO_LOAD_TIMEOUT     3
#define VIDEO_LOAD_OVERFLOW    4
#define VIDEO_LOAD_FORMAT      5
#define VIDEO_LOAD_FULL        6

#define VIDEO_TEMP_CAPACITY    0x02000000u

void video_open(void);
void video_close(void);
void video_shutdown(void);
void video_release_graphics(void);
void video_tick(void);
/* Keep keyboard events queued in hardware while a DMA frame owns the buffers. */
int video_input_ready(void);
void video_handle_key(unsigned int key_type, unsigned int key_ascii);
int video_uart_load(unsigned int size, const char *name);
int video_save_flash(void);
int video_restore_flash(void);
int video_play_index(unsigned int index);
int video_play_temp(void);
int video_next(int direction);
int video_remove_index(unsigned int index);
int video_remove_temp(void);
int video_temp_stat(const char **name, unsigned int *size);
unsigned int video_temp_free(void);
void video_print_load_diagnosis(void);

#endif
