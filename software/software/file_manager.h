#ifndef LAB12_FILE_MANAGER_H
#define LAB12_FILE_MANAGER_H

#define FM_ACTION_NONE   0
#define FM_ACTION_MUSIC  1
#define FM_ACTION_VIDEO  2
#define FM_ACTION_TEXT   3
#define FM_ACTION_CODE   4

void file_manager_open(void);
void file_manager_shutdown(void);
int file_manager_handle_key(unsigned int key_type, unsigned int key_ascii);
const char *file_manager_selected_path(void);

#endif
