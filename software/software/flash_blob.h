#ifndef LAB12_FLASH_BLOB_H
#define LAB12_FLASH_BLOB_H

#define FLASH_BLOB_OK       0
#define FLASH_BLOB_EMPTY    1
#define FLASH_BLOB_ERROR   -1

int flash_blob_save(unsigned int base, unsigned int capacity,
                    unsigned int magic, const unsigned char *data,
                    unsigned int size);
int flash_blob_load(unsigned int base, unsigned int capacity,
                    unsigned int magic, unsigned char *data,
                    unsigned int maximum_size, unsigned int *actual_size);
unsigned int flash_blob_checksum(const unsigned char *data,
                                 unsigned int size);

#endif
