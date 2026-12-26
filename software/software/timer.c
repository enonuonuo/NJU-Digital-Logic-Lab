#include "timer.h"

#define TIMER_MS_ADDRESS  0x00400000u
#define TIMER_MS          (*(volatile unsigned int *)TIMER_MS_ADDRESS)

unsigned int timer_read_ms(void)
{
    return TIMER_MS;
}
