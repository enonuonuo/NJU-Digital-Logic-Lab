#ifndef LAB12_FLASH_LAYOUT_H
#define LAB12_FLASH_LAYOUT_H

/* 16 MiB Flash: offsets 0-8 MiB are reserved for FPGA configuration. */
#define FLASH_RAMFS_BASE       0x00820000u
#define FLASH_RAMFS_CAPACITY   0x00100000u
#define FLASH_WAV_BASE         0x00920000u
#define FLASH_WAV_CAPACITY     0x00200000u
#define FLASH_RLV_BASE         0x00b20000u
#define FLASH_RLV_CAPACITY     0x00100000u
/* Large videos use the 32 MiB DDR temporary area.  The former second MiB of
   persistent RLV storage now holds the matching TinyCC compiler payload. */
#define FLASH_TCC_BASE         0x00c20000u
#define FLASH_TCC_CAPACITY     0x00100000u
/* The 12 KiB Helix table fits the otherwise unused 128 KiB gap at 8 MiB.
   Its former 1 MiB region now holds the full 1024x768 desktop background. */
#define FLASH_MP3_TABLES_BASE  0x00800000u
#define FLASH_MP3_TABLES_CAPACITY 0x00020000u
#define FLASH_BACKGROUND_BASE  0x00d20000u
#define FLASH_BACKGROUND_CAPACITY 0x00100000u
#define FLASH_MP3_BASE         0x00e20000u
#define FLASH_MP3_CAPACITY     0x001e0000u

#define FLASH_MAGIC_RAMFS      0x52414d46u
#define FLASH_MAGIC_WAV        0x57415645u
#define FLASH_MAGIC_RLV        0x524c5631u
#define FLASH_MAGIC_MP3_TABLES 0x4d505354u
#define FLASH_MAGIC_BACKGROUND 0x42474b32u
#define FLASH_MAGIC_MP3        0x4d503344u
#define FLASH_MAGIC_WAV_LIBRARY 0x57414c42u
#define FLASH_MAGIC_RLV_LIBRARY 0x524c4942u
#define FLASH_MAGIC_MP3_LIBRARY 0x4d504c42u
#define FLASH_MAGIC_TCC        0x31434354u

#endif
