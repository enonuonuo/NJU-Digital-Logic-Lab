#include "sys.h"
#include "timer.h"
#include "ddrtest.h"

#define DDR_STATUS  (*(volatile unsigned int *)0x00500000u)
#define DDR_DEBUG   (*(volatile unsigned int *)0x00500004u)
#define DDR_BASE    ((volatile unsigned int *)0x10000000u)
#define DDR_LAST    ((volatile unsigned int *)0x17fffffcu)

static void puthex(unsigned int value)
{
    unsigned int shift;

    putstr("0x");
    for (shift = 28u; ; shift -= 4u) {
        unsigned int digit = (value >> shift) & 0xfu;
        putch((char)(digit < 10u ? '0' + digit : 'a' + digit - 10u));
        if (shift == 0u)
            break;
    }
}

static int check_word(unsigned int section, unsigned int index,
                      unsigned int got, unsigned int expected)
{
    if (got == expected)
        return 1;

    putstr("ddrtest FAIL: section ");
    putuint(section);
    putstr(", index ");
    putuint(index);
    putstr(", got ");
    puthex(got);
    putstr(", expected ");
    puthex(expected);
    putch('\n');
    putstr("DDR AXI status: ");
    puthex(DDR_DEBUG);
    putch('\n');
    return 0;
}

void ddrtest_run(void)
{
    unsigned int start = timer_read_ms();
    unsigned int index;
    unsigned int expected;
    volatile unsigned char *bytes;
    volatile unsigned short *halves;
    volatile unsigned int *address_words[5];
    unsigned int address_patterns[5];
    unsigned int checks = 0u;

    putstr("DDR2 calibration: waiting...\n");
    while ((DDR_STATUS & 1u) == 0u) {
        if (timer_read_ms() - start >= 2000u) {
            putstr("ddrtest FAIL: DDR2 calibration timeout\n");
            return;
        }
    }
    putstr("DDR2 calibration: PASS\n");

    // Consecutive words test both data integrity and incremental addressing.
    for (index = 0u; index < 64u; index++)
        DDR_BASE[index] = 0xa5a50000u ^ (index * 0x01010101u);

    for (index = 0u; index < 64u; index++) {
        expected = 0xa5a50000u ^ (index * 0x01010101u);
        if (!check_word(1u, index, DDR_BASE[index], expected))
            return;
        checks++;
    }

    // Exercise all four byte lanes independently.
    DDR_BASE[64] = 0x11223344u;
    bytes = (volatile unsigned char *)&DDR_BASE[64];
    bytes[0] = 0x7fu;
    if (!check_word(2u, 0u, DDR_BASE[64], 0x1122337fu)) return;
    bytes[1] = 0x80u;
    if (!check_word(2u, 1u, DDR_BASE[64], 0x1122807fu)) return;
    bytes[2] = 0xa5u;
    if (!check_word(2u, 2u, DDR_BASE[64], 0x11a5807fu)) return;
    bytes[3] = 0x5au;
    if (!check_word(2u, 3u, DDR_BASE[64], 0x5aa5807fu)) return;
    checks += 4u;

    // Exercise both halfword lanes without disturbing the other half.
    DDR_BASE[65] = 0x33445566u;
    halves = (volatile unsigned short *)&DDR_BASE[65];
    halves[0] = 0xabcdu;
    if (!check_word(3u, 0u, DDR_BASE[65], 0x3344abcdu)) return;
    halves[1] = 0xeff0u;
    if (!check_word(3u, 1u, DDR_BASE[65], 0xeff0abcdu)) return;
    checks += 2u;

    // Check separated addresses and the final word of the 128 MiB window.
    address_words[0] = &DDR_BASE[0];
    address_words[1] = (volatile unsigned int *)0x10001000u;
    address_words[2] = (volatile unsigned int *)0x10100000u;
    /* Use the media packing scratch area, not the first WAV slot. */
    address_words[3] = (volatile unsigned int *)0x17800000u;
    address_words[4] = DDR_LAST;
    address_patterns[0] = 0x01234567u;
    address_patterns[1] = 0x89abcdefu;
    address_patterns[2] = 0x55aa33ccu;
    address_patterns[3] = 0xf0e0d0c0u;
    address_patterns[4] = 0xdeadc0deu;

    for (index = 0u; index < 5u; index++)
        *address_words[index] = address_patterns[index];
    for (index = 0u; index < 5u; index++) {
        if (!check_word(4u, index, *address_words[index],
                        address_patterns[index]))
            return;
        checks++;
    }

    putstr("ddrtest PASS: ");
    putuint(checks);
    putstr(" checks, 128 MiB mapped\n");
}
