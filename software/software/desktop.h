#ifndef LAB12_DESKTOP_H
#define LAB12_DESKTOP_H

#include "tasks.h"

#define DESKTOP_ACTION_NONE      0
#define DESKTOP_ACTION_TERMINAL  1
#define DESKTOP_ACTION_MUSIC     2
#define DESKTOP_ACTION_VIDEO     3
#define DESKTOP_ACTION_CALCULATOR 4
#define DESKTOP_ACTION_FILES      5
#define DESKTOP_ACTION_CODE       6
#define DESKTOP_ACTION_CLOSE      7

void desktop_open(void);
void desktop_invalidate(void);
void desktop_tick(void);
int desktop_handle_key(unsigned int key_type, unsigned int key_ascii);
task_id desktop_selected_task(void);
unsigned int desktop_asset_selftest(void);

#endif
