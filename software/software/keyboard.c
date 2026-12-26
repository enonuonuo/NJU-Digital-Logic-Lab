#include "keyboard.h"

#define KBD_DATA_ADDRESS    0x00300000u
#define KBD_STATUS_ADDRESS  0x00300004u

#define KBD_DATA    (*(volatile unsigned int *)KBD_DATA_ADDRESS)
#define KBD_STATUS  (*(volatile unsigned int *)KBD_STATUS_ADDRESS)

int keyboard_read_event(unsigned int *key_type, unsigned int *key_ascii)
{
    unsigned int event;

    if ((KBD_STATUS & 0x1fu) == 0u)
        return 0;

    event = KBD_DATA;
    *key_type = (event >> 8) & 0x7u;
    *key_ascii = event & 0xffu;
    return 1;
}
