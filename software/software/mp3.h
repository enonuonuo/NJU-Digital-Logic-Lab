#ifndef LAB12_MP3_H
#define LAB12_MP3_H

#define MP3_OK               0
#define MP3_LOAD_BAD_SIZE    1
#define MP3_LOAD_DDR         2
#define MP3_LOAD_TIMEOUT     3
#define MP3_LOAD_OVERFLOW    4
#define MP3_LOAD_FORMAT      5
#define MP3_LOAD_NO_TABLES   6
#define MP3_LOAD_DECODE      7
#define MP3_LOAD_CAPACITY    8
#define MP3_LOAD_FULL        9

int mp3_tables_uart_load(unsigned int size);
int mp3_uart_load(unsigned int size, const char *name);
int mp3_save_tables_flash(void);
int mp3_restore_tables_flash(void);
int mp3_save_flash(void);
int mp3_restore_flash(void);
int mp3_decode_and_play(void);
void mp3_decode_tick(void);
void mp3_cancel_decode(void);
int mp3_is_decoding(void);
const char *mp3_selected_name(void);
int mp3_play_index(unsigned int index);
int mp3_current_index(void);
void mp3_note_removed(unsigned int index);
void mp3_print_info(void);

#endif
