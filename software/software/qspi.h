#ifndef LAB12_QSPI_H
#define LAB12_QSPI_H

#define QSPI_FLASH_SIZE       0x01000000u
#define QSPI_USER_BASE        0x00800000u
#define QSPI_SECTOR_SIZE      0x00010000u
#define QSPI_TEST_ADDRESS     QSPI_USER_BASE
#define QSPI_TEST_SIZE        512u

#define QSPI_OK               0
#define QSPI_ERROR_TIMEOUT   -1
#define QSPI_ERROR_ID        -2
#define QSPI_ERROR_VERIFY    -3
#define QSPI_ERROR_PROTECTED -4
#define QSPI_ERROR_ARGUMENT  -5

int qspi_read_jedec_id(unsigned int *id);
int qspi_read(unsigned int address, unsigned char *data,
              unsigned int length);
int qspi_erase_sector(unsigned int address);
int qspi_write(unsigned int address, const unsigned char *data,
               unsigned int length);

/* The test uses only the first user-sector at Flash offset 8 MiB. */
int qspi_write_and_verify(void);
int qspi_verify_saved_test(void);

#endif
