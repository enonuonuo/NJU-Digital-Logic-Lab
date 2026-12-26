#include "tasks.h"

static task_state states[TASK_COUNT];

static int valid_task(task_id id)
{
    return (int)id >= 0 && id < TASK_COUNT;
}

void tasks_init(void)
{
    unsigned int index;
    for (index = 0u; index < (unsigned int)TASK_COUNT; index++)
        states[index] = TASK_STOPPED;
}

void tasks_activate(task_id id)
{
    unsigned int index;
    if (!valid_task(id))
        return;
    for (index = 0u; index < (unsigned int)TASK_COUNT; index++) {
        if (states[index] == TASK_FOREGROUND)
            states[index] = TASK_BACKGROUND;
    }
    states[(unsigned int)id] = TASK_FOREGROUND;
}

void tasks_background_all(void)
{
    unsigned int index;
    for (index = 0u; index < (unsigned int)TASK_COUNT; index++) {
        if (states[index] == TASK_FOREGROUND)
            states[index] = TASK_BACKGROUND;
    }
}

void tasks_mark_background(task_id id)
{
    if (valid_task(id) && states[(unsigned int)id] == TASK_STOPPED)
        states[(unsigned int)id] = TASK_BACKGROUND;
}

void tasks_close(task_id id)
{
    if (valid_task(id))
        states[(unsigned int)id] = TASK_STOPPED;
}

int tasks_is_running(task_id id)
{
    return valid_task(id) && states[(unsigned int)id] != TASK_STOPPED;
}

task_state tasks_get_state(task_id id)
{
    return valid_task(id) ? states[(unsigned int)id] : TASK_STOPPED;
}

unsigned int tasks_running_count(void)
{
    unsigned int index;
    unsigned int count = 0u;
    for (index = 0u; index < (unsigned int)TASK_COUNT; index++) {
        if (states[index] != TASK_STOPPED)
            count++;
    }
    return count;
}

const char *tasks_name(task_id id)
{
    static const char *const names[TASK_COUNT] = {
        "Terminal", "Music", "Video", "Calculator", "Files", "Code"
    };
    return valid_task(id) ? names[(unsigned int)id] : "Unknown";
}
