#include "flash_blob.h"
#include "qspi.h"
#include "music.h"

#define BLOB_HEADER_SIZE 16u
#define BLOB_DATA_OFFSET 0x1000u

typedef struct {
    unsigned int magic;
    unsigned int magic_inverse;
    unsigned int size;
    unsigned int checksum;
} blob_header;

unsigned int flash_blob_checksum(const unsigned char *data,
                                 unsigned int size)
{
    unsigned int crc = 0xffffffffu;
    unsigned int index;

    for (index = 0u; index < size; index++) {
        unsigned int bit;
        if ((index & 0xffu) == 0u)
            music_tick();
        crc ^= (unsigned int)data[index];
        for (bit = 0u; bit < 8u; bit++)
            crc = (crc >> 1) ^ ((crc & 1u) != 0u ? 0xedb88320u : 0u);
    }

    return ~crc;
}

static void store32(unsigned char *data, unsigned int value)
{
    data[0] = (unsigned char)value;
    data[1] = (unsigned char)(value >> 8);
    data[2] = (unsigned char)(value >> 16);
    data[3] = (unsigned char)(value >> 24);
}

static unsigned int load32(const unsigned char *data)
{
    return (unsigned int)data[0] |
           ((unsigned int)data[1] << 8) |
           ((unsigned int)data[2] << 16) |
           ((unsigned int)data[3] << 24);
}

int flash_blob_save(unsigned int base, unsigned int capacity,
                    unsigned int magic, const unsigned char *data,
                    unsigned int size)
{
    unsigned char header[BLOB_HEADER_SIZE];
    unsigned int used = BLOB_DATA_OFFSET + size;
    unsigned int sectors;
    unsigned int index;
    int status;

    if (data == 0 || size == 0u || capacity <= BLOB_DATA_OFFSET ||
        used < size || used > capacity || base < QSPI_USER_BASE ||
        base >= QSPI_FLASH_SIZE || capacity > QSPI_FLASH_SIZE - base)
        return FLASH_BLOB_ERROR;

    sectors = (used + QSPI_SECTOR_SIZE - 1u) / QSPI_SECTOR_SIZE;
    for (index = 0u; index < sectors; index++) {
        status = qspi_erase_sector(base + index * QSPI_SECTOR_SIZE);
        if (status != QSPI_OK)
            return FLASH_BLOB_ERROR;
    }

    status = qspi_write(base + BLOB_DATA_OFFSET, data, size);
    if (status != QSPI_OK)
        return FLASH_BLOB_ERROR;

    store32(header, magic);
    store32(header + 4u, ~magic);
    store32(header + 8u, size);
    store32(header + 12u, flash_blob_checksum(data, size));
    status = qspi_write(base, header, BLOB_HEADER_SIZE);
    return status == QSPI_OK ? FLASH_BLOB_OK : FLASH_BLOB_ERROR;
}

int flash_blob_load(unsigned int base, unsigned int capacity,
                    unsigned int magic, unsigned char *data,
                    unsigned int maximum_size, unsigned int *actual_size)
{
    unsigned char header[BLOB_HEADER_SIZE];
    unsigned int size;
    unsigned int checksum;
    int status;

    if (data == 0 || actual_size == 0 || capacity <= BLOB_DATA_OFFSET ||
        base < QSPI_USER_BASE || base >= QSPI_FLASH_SIZE ||
        capacity > QSPI_FLASH_SIZE - base)
        return FLASH_BLOB_ERROR;

    status = qspi_read(base, header, BLOB_HEADER_SIZE);
    if (status != QSPI_OK)
        return FLASH_BLOB_ERROR;
    if (load32(header) != magic || load32(header + 4u) != ~magic)
        return FLASH_BLOB_EMPTY;

    size = load32(header + 8u);
    checksum = load32(header + 12u);
    if (size == 0u || size > maximum_size ||
        size > capacity - BLOB_DATA_OFFSET)
        return FLASH_BLOB_ERROR;

    status = qspi_read(base + BLOB_DATA_OFFSET, data, size);
    if (status != QSPI_OK)
        return FLASH_BLOB_ERROR;
    if (flash_blob_checksum(data, size) != checksum)
        return FLASH_BLOB_ERROR;

    *actual_size = size;
    return FLASH_BLOB_OK;
}
