#include "sys.h"
#include "timer.h"
#include "ifetch_test.h"

#define DDR_STATUS          (*(volatile unsigned int *)0x00500000u)
#define ICACHE_INVALIDATE   (*(volatile unsigned int *)0x00500010u)
#define ICACHE_STATUS       (*(volatile unsigned int *)0x00500014u)
#define IFETCH_TEST_ADDRESS 0x10200000u

typedef unsigned int (*ifetch_function)(unsigned int);

void ifetch_test_run(void)
{
    /* addi a0,a0,7; slli a0,a0,1; addi a0,a0,-3; ret */
    static const unsigned int code[4] = {
        0x00750513u, 0x00151513u, 0xffd50513u, 0x00008067u
    };
    volatile unsigned int *destination =
        (volatile unsigned int *)IFETCH_TEST_ADDRESS;
    ifetch_function function = (ifetch_function)IFETCH_TEST_ADDRESS;
    unsigned int before;
    unsigned int after;
    unsigned int hit_delta;
    unsigned int miss_delta;
    unsigned int result;
    unsigned int index;
    unsigned int start = timer_read_ms();

    while ((DDR_STATUS & 1u) == 0u) {
        if (timer_read_ms() - start >= 2000u) {
            putstr("ifetest FAIL: DDR2 calibration timeout\n");
            return;
        }
    }

    before = ICACHE_STATUS;
    for (index = 0u; index < 4u; index++)
        destination[index] = code[index];

    /* D-Cache writes are already through to DDR. The old instruction line,
       if present, must be discarded before the new function is entered. */
    ICACHE_INVALIDATE = 1u;
    result = function(20u);
    after = ICACHE_STATUS;

    hit_delta = ((after >> 16) + 65536u - (before >> 16)) & 0xffffu;
    miss_delta = ((after & 0xffffu) + 65536u -
                  (before & 0xffffu)) & 0xffffu;

    if (result != 51u) {
        putstr("ifetest FAIL: got ");
        putuint(result);
        putstr(", expected 51\n");
        return;
    }
    if (miss_delta < 1u || hit_delta < 3u) {
        putstr("ifetest FAIL: unexpected I-Cache counters, hits +");
        putuint(hit_delta);
        putstr(", misses +");
        putuint(miss_delta);
        putch('\n');
        return;
    }

    putstr("ifetest PASS: DDR function returned 51, I-Cache hits +");
    putuint(hit_delta);
    putstr(", misses +");
    putuint(miss_delta);
    putch('\n');
}
