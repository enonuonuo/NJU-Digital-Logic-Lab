#include <setjmp.h>
#include <stdio.h>

extern unsigned char _data_start[];
extern unsigned char _data_end[];
extern unsigned char _bss_start[];
extern unsigned char _bss_end[];

#define DATA_IMAGE_INITIAL 0x494e4954u
#define DATA_IMAGE_USED    0x55534544u
#define DATA_BACKUP_ADDRESS 0x15f00000u

/* Nonzero initial data places this state in .data, not in the cleared BSS. */
static volatile unsigned int data_image_state = DATA_IMAGE_INITIAL;

static void reset_data_image(void)
{
    volatile unsigned char *backup =
        (volatile unsigned char *)DATA_BACKUP_ADDRESS;
    unsigned char *position = _data_start;

    if (data_image_state == DATA_IMAGE_INITIAL) {
        while (position < _data_end)
            *backup++ = *position++;
    } else {
        while (position < _data_end)
            *position++ = *backup++;
    }
    data_image_state = DATA_IMAGE_USED;
}

/* The upstream TinyCC command-line driver, renamed to avoid the OS main(). */
int tcc_cli_main(int argc, char **argv);

jmp_buf tcc_exit_environment;
volatile int tcc_exit_environment_active;
int tcc_exit_status;

int tcc_payload_main(int argc, char **argv)
{
    unsigned char *position;
    int result;

    /* Restore Newlib/TinyCC data as well as BSS between command invocations. */
    reset_data_image();
    position = _bss_start;

    /* A payload can be invoked repeatedly without resetting the system. */
    while (position < _bss_end)
        *position++ = 0u;

    tcc_exit_status = 0;
    setvbuf(stdout, (char *)0, _IONBF, 0u);
    setvbuf(stderr, (char *)0, _IONBF, 0u);
    tcc_exit_environment_active = 1;
    if (setjmp(tcc_exit_environment) != 0) {
        tcc_exit_environment_active = 0;
        return tcc_exit_status;
    }

    result = tcc_cli_main(argc, argv);
    fflush(NULL);
    tcc_exit_environment_active = 0;
    return result;
}
