#ifndef LAB12_ROMFS_H
#define LAB12_ROMFS_H

typedef struct {
    const char *path;
    const unsigned char *data;
    unsigned int size;
} romfs_file;

/* Return 0 on success and -1 when the path or index is invalid. */
int romfs_open(const char *path, romfs_file *file);
int romfs_stat(unsigned int index, romfs_file *file);
unsigned int romfs_count(void);

#endif
