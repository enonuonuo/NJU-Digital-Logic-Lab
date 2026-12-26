#ifndef LAB12_RAMFS_H
#define LAB12_RAMFS_H

#define RAMFS_MAX_ENTRIES   32u
#define RAMFS_PATH_MAX      56u
#define RAMFS_FILE_MAX      16384u
#define RAMFS_SCRATCH_ADDR  0x14200000u

#define RAMFS_STATE_FILE      1u
#define RAMFS_STATE_DIRECTORY 2u

#define RAMFS_OK          0
#define RAMFS_ERROR      -1
#define RAMFS_EXISTS     -2
#define RAMFS_FULL       -3
#define RAMFS_NO_PARENT  -4
#define RAMFS_NOT_READY  -5

typedef struct {
    const char *path;
    unsigned char *data;
    unsigned int size;
    unsigned int state;
} ramfs_file;

/* RAMFS lives at DDR2 physical offset 64 MiB, away from ddrtest addresses. */
int ramfs_init(void);
unsigned int ramfs_count(void);
int ramfs_stat(unsigned int index, ramfs_file *file);
int ramfs_open(const char *path, ramfs_file *file);
int ramfs_create(const char *path, int directory);
int ramfs_write(const char *path, const unsigned char *data,
                unsigned int size);
int ramfs_remove(const char *path);
int ramfs_exists(const char *path);
int ramfs_is_dir(const char *path);
int ramfs_save_flash(void);
int ramfs_load_flash(void);

/* Returns zero on success, or a positive failing-check number. */
int ramfs_selftest(void);

#endif
