#include "tcc_loader.h"
#include "sys.h"
#include "timer.h"
#include "uart_stream.h"
#include "music.h"
#include "flash_blob.h"
#include "flash_layout.h"

/* Keep the compiler away from desktop, application and video buffers.
   MP3 media ends at 0x157fffff; MP3 PCM starts at 0x16000000. */
#define TCC_PAYLOAD_ADDRESS 0x15800000u
#define TCC_PAYLOAD_MAX     0x00400000u
#define DDR_STATUS          (*(volatile unsigned int *)0x00500000u)
#define ICACHE_INVALIDATE   (*(volatile unsigned int *)0x00500010u)

static int payload_loaded;
static unsigned int payload_size;

int tcc_loader_load(unsigned int size)
{
    volatile unsigned char *destination =
        (volatile unsigned char *)TCC_PAYLOAD_ADDRESS;
    unsigned int received = 0u;
    unsigned int start_ms;
    unsigned int last_byte_ms;
    int status = TCC_LOAD_OK;

    payload_loaded = 0;
    payload_size = 0u;
    if ((DDR_STATUS & 1u) == 0u)
        return TCC_LOAD_DDR;
    if (size < 16u || size > TCC_PAYLOAD_MAX)
        return TCC_LOAD_SIZE;

    uart_stream_begin();
    start_ms = timer_read_ms();
    last_byte_ms = start_ms;
    while (received < size) {
        unsigned char value;
        unsigned int now;
        music_tick();
        now = timer_read_ms();

        if (uart_stream_read(&value)) {
            destination[received] = value;
            received++;
            last_byte_ms = now;
        } else if ((received == 0u && now - start_ms > 30000u) ||
                   (received != 0u && now - last_byte_ms > 10000u)) {
            status = TCC_LOAD_TIMEOUT;
            break;
        }
        if (uart_stream_overflowed()) {
            status = TCC_LOAD_OVERFLOW;
            break;
        }
    }
    uart_stream_end();

    if (status != TCC_LOAD_OK)
        return status;

    payload_loaded = 1;
    payload_size = size;
    ICACHE_INVALIDATE = 1u;
    return TCC_LOAD_OK;
}

int tcc_loader_save_flash(void)
{
    if (!payload_loaded || payload_size < 16u)
        return FLASH_BLOB_EMPTY;
    return flash_blob_save(FLASH_TCC_BASE, FLASH_TCC_CAPACITY,
                           FLASH_MAGIC_TCC,
                           (const unsigned char *)TCC_PAYLOAD_ADDRESS,
                           payload_size);
}

int tcc_loader_restore_flash(void)
{
    unsigned int actual_size = 0u;
    int status;

    payload_loaded = 0;
    payload_size = 0u;
    if ((DDR_STATUS & 1u) == 0u)
        return FLASH_BLOB_ERROR;
    status = flash_blob_load(FLASH_TCC_BASE, FLASH_TCC_CAPACITY,
                             FLASH_MAGIC_TCC,
                             (unsigned char *)TCC_PAYLOAD_ADDRESS,
                             FLASH_TCC_CAPACITY - 0x1000u, &actual_size);
    if (status == FLASH_BLOB_OK) {
        if (actual_size < 16u || actual_size > TCC_PAYLOAD_MAX)
            return FLASH_BLOB_ERROR;
        payload_loaded = 1;
        payload_size = actual_size;
        ICACHE_INVALIDATE = 1u;
    }
    return status;
}

int tcc_loader_is_loaded(void)
{
    return payload_loaded;
}

unsigned int tcc_loader_size(void)
{
    return payload_size;
}

int tcc_loader_execute(char *arguments)
{
    static char program_name[] = "tcc";
    typedef int (*payload_entry)(int argc, char **argv);
    payload_entry entry = (payload_entry)TCC_PAYLOAD_ADDRESS;
    char *argv[16];
    int argc = 0;
    char *cursor = arguments;

    if (!payload_loaded) {
        putstr("tcc: compiler is not loaded; use restore or tcc_upload.ps1\n");
        return -1;
    }

    argv[argc++] = program_name;
    while (cursor != 0 && *cursor != '\0' && argc < 16) {
        while (*cursor == ' ' || *cursor == '\t')
            cursor++;
        if (*cursor == '\0')
            break;
        argv[argc++] = cursor;
        while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t')
            cursor++;
        if (*cursor != '\0')
            *cursor++ = '\0';
    }

    ICACHE_INVALIDATE = 1u;
    return entry(argc, argv);
}
