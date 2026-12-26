#include "music.h"

#define AUDIO_STATUS (*(volatile unsigned int *)0x00600000u)

/* The marker is observed by the testbench on the same AXI bus as audio. */
#define TEST_DONE    (*(volatile unsigned int *)0x0010ff00u)
#define TEST_ERROR   (*(volatile unsigned int *)0x0010ff04u)

static const unsigned char test_wav[44u + 2048u]
    __attribute__((section(".test_wav"))) = {
    'R', 'I', 'F', 'F', 0x2cu, 0x08u, 0x00u, 0x00u,
    'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
    16u, 0u, 0u, 0u, 1u, 0u, 1u, 0u,
    0x80u, 0xbbu, 0x00u, 0x00u, 0x00u, 0x77u, 0x01u, 0x00u,
    2u, 0u, 16u, 0u, 'd', 'a', 't', 'a',
    0x00u, 0x08u, 0x00u, 0x00u,
    0x00u, 0x00u, 0xffu, 0x7fu, 0x00u, 0x80u, 0xffu, 0xffu,
    0x34u, 0x12u, 0xccu, 0xedu, 0x00u, 0x40u, 0x00u, 0xc0u
};

__asm__(
    ".section bootentry,\"ax\",@progbits\n"
    ".global entry\n"
    "entry:\n"
    "lui sp, 0x00110\n"
    "jal ra, main\n"
    "1: jal zero, 1b\n"
);

extern unsigned char _bss_start[];
extern unsigned char _bss_end[];

int main(void)
{
    volatile unsigned char *bss = _bss_start;
    unsigned int error = 0u;
    unsigned int status;
    unsigned int before;
    unsigned int after;

    while (bss < _bss_end) {
        *bss = 0u;
        bss++;
    }

    if (music_use_wav_memory(test_wav, sizeof(test_wav), 1, "MMIO test") !=
        MUSIC_LOAD_OK)
        error |= 1u;

    before = AUDIO_STATUS;
    music_audio_tick();
    music_audio_tick();
    after = AUDIO_STATUS;

    if ((before & 1u) == 0u || (after & 1u) == 0u)
        error |= 2u;
    /* Two refills minus a small number of samples consumed by playback. */
    if ((after >> 16) < 1792u || (after >> 16) > 1920u)
        error |= 4u;

    TEST_ERROR = error;
    TEST_DONE = 1u;
    status = after;
    (void)status;
    for (;;) {
    }
}
