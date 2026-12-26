#ifndef LAB12_TASKS_H
#define LAB12_TASKS_H

typedef enum {
    TASK_TERMINAL = 0,
    TASK_MUSIC = 1,
    TASK_VIDEO = 2,
    TASK_CALCULATOR = 3,
    TASK_FILES = 4,
    TASK_CODE = 5,
    TASK_COUNT = 6
} task_id;

typedef enum {
    TASK_STOPPED = 0,
    TASK_BACKGROUND = 1,
    TASK_FOREGROUND = 2
} task_state;

void tasks_init(void);
void tasks_activate(task_id id);
void tasks_mark_background(task_id id);
void tasks_background_all(void);
void tasks_close(task_id id);
int tasks_is_running(task_id id);
task_state tasks_get_state(task_id id);
unsigned int tasks_running_count(void);
const char *tasks_name(task_id id);

#endif
