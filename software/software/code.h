#ifndef LAB12_CODE_H
#define LAB12_CODE_H

#define CODE_ACTION_NONE 0
#define CODE_ACTION_EDIT 1
#define CODE_ACTION_RUN  2
#define CODE_ACTION_NEW  3

void code_open(void);
void code_shutdown(void);
int code_handle_key(unsigned int key_type, unsigned int key_ascii);
int code_ensure_source(void);
int code_new_source(void);
void code_set_source_path(const char *path);
const char *code_source_path(void);
void code_set_status(const char *message);

#endif
