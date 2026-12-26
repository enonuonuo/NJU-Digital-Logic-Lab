#include "qspi.h"
#include "timer.h"
#include "music.h"

#define QSPI_CONTROL (*(volatile unsigned int *)0x00800000u)
#define QSPI_DATA    (*(volatile unsigned int *)0x00800004u)
#define QSPI_STATUS  (*(volatile unsigned int *)0x00800008u)

#define CMD_READ          0x03u
#define CMD_WRITE_ENABLE  0x06u
#define CMD_PAGE_PROGRAM  0x02u
#define CMD_READ_STATUS   0x05u
#define CMD_READ_ID       0x9fu
#define CMD_SECTOR_ERASE  0xd8u

#define STATUS_WIP 0x01u
#define STATUS_WEL 0x02u

static unsigned char test_buffer[QSPI_TEST_SIZE];

static void flash_select(void)
{
    QSPI_CONTROL = 0u;
}

static void flash_deselect(void)
{
    QSPI_CONTROL = 1u;
}

static int spi_transfer(unsigned char transmitted, unsigned char *received)
{
    unsigned int start = timer_read_ms();

    while ((QSPI_STATUS & 1u) != 0u) {
        music_tick();
        if (timer_read_ms() - start > 10u)
            return QSPI_ERROR_TIMEOUT;
    }

    QSPI_DATA = (unsigned int)transmitted;
    start = timer_read_ms();
    while ((QSPI_STATUS & 1u) != 0u) {
        music_tick();
        if (timer_read_ms() - start > 10u)
            return QSPI_ERROR_TIMEOUT;
    }

    if (received != 0)
        *received = (unsigned char)(QSPI_DATA & 0xffu);
    return QSPI_OK;
}

static int read_status(unsigned char *status)
{
    int result;

    flash_select();
    result = spi_transfer(CMD_READ_STATUS, 0);
    if (result == QSPI_OK)
        result = spi_transfer(0u, status);
    flash_deselect();
    return result;
}

static int wait_ready(unsigned int timeout_ms)
{
    unsigned int start = timer_read_ms();

    for (;;) {
        unsigned char status = 0u;
        int result;
        music_tick();
        result = read_status(&status);

        if (result != QSPI_OK)
            return result;
        if ((status & STATUS_WIP) == 0u)
            return QSPI_OK;
        if (timer_read_ms() - start > timeout_ms)
            return QSPI_ERROR_TIMEOUT;
    }
}

static int write_enable(void)
{
    unsigned char status = 0u;
    int result;

    flash_select();
    result = spi_transfer(CMD_WRITE_ENABLE, 0);
    flash_deselect();
    if (result != QSPI_OK)
        return result;

    result = read_status(&status);
    if (result != QSPI_OK)
        return result;
    return (status & STATUS_WEL) != 0u ? QSPI_OK : QSPI_ERROR_PROTECTED;
}

static int send_address(unsigned int address)
{
    int result = spi_transfer((unsigned char)(address >> 16), 0);

    if (result == QSPI_OK)
        result = spi_transfer((unsigned char)(address >> 8), 0);
    if (result == QSPI_OK)
        result = spi_transfer((unsigned char)address, 0);
    return result;
}

int qspi_read_jedec_id(unsigned int *id)
{
    unsigned char manufacturer = 0u;
    unsigned char memory_type = 0u;
    unsigned char capacity = 0u;
    int result;

    if (id == 0)
        return QSPI_ERROR_ARGUMENT;

    flash_select();
    result = spi_transfer(CMD_READ_ID, 0);
    if (result == QSPI_OK)
        result = spi_transfer(0u, &manufacturer);
    if (result == QSPI_OK)
        result = spi_transfer(0u, &memory_type);
    if (result == QSPI_OK)
        result = spi_transfer(0u, &capacity);
    flash_deselect();

    *id = ((unsigned int)manufacturer << 16) |
          ((unsigned int)memory_type << 8) | (unsigned int)capacity;
    if (result != QSPI_OK)
        return result;
    return *id != 0u && *id != 0x00ffffffu ? QSPI_OK : QSPI_ERROR_ID;
}

int qspi_read(unsigned int address, unsigned char *data,
              unsigned int length)
{
    unsigned int index;
    int result;

    if (data == 0 || address > QSPI_FLASH_SIZE ||
        length > QSPI_FLASH_SIZE - address)
        return QSPI_ERROR_ARGUMENT;
    if (length == 0u)
        return QSPI_OK;

    result = wait_ready(100u);
    if (result != QSPI_OK)
        return result;

    flash_select();
    result = spi_transfer(CMD_READ, 0);
    if (result == QSPI_OK)
        result = send_address(address);
    for (index = 0u; index < length && result == QSPI_OK; index++) {
        result = spi_transfer(0u, data + index);
        music_tick();
    }
    flash_deselect();
    return result;
}

int qspi_erase_sector(unsigned int address)
{
    int result;

    if (address < QSPI_USER_BASE || address >= QSPI_FLASH_SIZE ||
        (address & (QSPI_SECTOR_SIZE - 1u)) != 0u)
        return QSPI_ERROR_ARGUMENT;

    result = wait_ready(100u);
    if (result != QSPI_OK)
        return result;
    result = write_enable();
    if (result != QSPI_OK)
        return result;

    flash_select();
    result = spi_transfer(CMD_SECTOR_ERASE, 0);
    if (result == QSPI_OK)
        result = send_address(address);
    flash_deselect();
    if (result != QSPI_OK)
        return result;
    return wait_ready(5000u);
}

int qspi_write(unsigned int address, const unsigned char *data,
               unsigned int length)
{
    if (data == 0 || address < QSPI_USER_BASE ||
        address > QSPI_FLASH_SIZE || length > QSPI_FLASH_SIZE - address)
        return QSPI_ERROR_ARGUMENT;

    while (length != 0u) {
        unsigned int page_space = 256u - (address & 0xffu);
        unsigned int count = length < page_space ? length : page_space;
        unsigned int index;
        int result = wait_ready(100u);

        if (result != QSPI_OK)
            return result;
        result = write_enable();
        if (result != QSPI_OK)
            return result;

        flash_select();
        result = spi_transfer(CMD_PAGE_PROGRAM, 0);
        if (result == QSPI_OK)
            result = send_address(address);
        for (index = 0u; index < count && result == QSPI_OK; index++) {
            result = spi_transfer(data[index], 0);
            music_tick();
        }
        flash_deselect();
        if (result != QSPI_OK)
            return result;
        result = wait_ready(100u);
        if (result != QSPI_OK)
            return result;

        address += count;
        data += count;
        length -= count;
    }

    return QSPI_OK;
}

static unsigned char expected_test_byte(unsigned int index)
{
    return (unsigned char)((index * 13u + 0x5au) & 0xffu);
}

static int verify_test_data(void)
{
    unsigned int index;
    int result = qspi_read(QSPI_TEST_ADDRESS, test_buffer, QSPI_TEST_SIZE);

    if (result != QSPI_OK)
        return result;
    for (index = 0u; index < QSPI_TEST_SIZE; index++) {
        if (test_buffer[index] != expected_test_byte(index))
            return QSPI_ERROR_VERIFY;
    }
    return QSPI_OK;
}

int qspi_write_and_verify(void)
{
    unsigned int index;
    int result;

    for (index = 0u; index < QSPI_TEST_SIZE; index++)
        test_buffer[index] = expected_test_byte(index);

    result = qspi_erase_sector(QSPI_TEST_ADDRESS);
    if (result != QSPI_OK)
        return result;
    result = qspi_write(QSPI_TEST_ADDRESS, test_buffer, QSPI_TEST_SIZE);
    if (result != QSPI_OK)
        return result;
    return verify_test_data();
}

int qspi_verify_saved_test(void)
{
    return verify_test_data();
}
