#ifndef LAB12_MUSIC_H
#define LAB12_MUSIC_H

#define MUSIC_LOAD_OK          0
#define MUSIC_LOAD_BAD_SIZE    1
#define MUSIC_LOAD_DDR         2
#define MUSIC_LOAD_TIMEOUT     3
#define MUSIC_LOAD_OVERFLOW    4
#define MUSIC_LOAD_FORMAT      5
#define MUSIC_LOAD_FULL        6

typedef struct {
    const volatile unsigned char *data;
    unsigned int sample_rate;
    unsigned int frame_count;
    const char *name;
} mp3_pcm_description;

void music_init(void);
void music_open(void);
void music_close(void);
void music_shutdown(void);
void music_tick(void);
/* Refill only the PCM FIFO. Safe inside graphics/DMA waits: unlike
   music_tick(), this never decodes MP3 data or touches the display. */
void music_audio_tick(void);
void music_print_audio_status(void);
void music_handle_key(unsigned int key_type, unsigned int key_ascii);
int music_is_playing(void);
void music_set_playing(int playing);
void music_restart(void);
int music_uart_load(unsigned int size, const char *name);
int music_save_flash(void);
int music_restore_flash(void);
void music_use_mp3_pcm(const mp3_pcm_description *description);
int music_use_wav_memory(const volatile unsigned char *file, unsigned int size,
                         int playing, const char *name);
int music_wav_memory_active(const volatile unsigned char *file);
int music_play_media(unsigned int type, unsigned int index);
int music_next(int direction);
int music_remove_media(unsigned int type, unsigned int index);
void music_wav_diagnose(void);

#endif
