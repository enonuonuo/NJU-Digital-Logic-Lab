#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/time.h>

#include "../software/romfs.h"
#include "../software/ramfs.h"

/* Resolved from software/software/main.elf with ld --just-symbols. */
void putch(char ch);
unsigned int timer_read_ms(void);

extern unsigned char _heap_start[];
extern unsigned char _heap_end[];
extern jmp_buf tcc_exit_environment;
extern volatile int tcc_exit_environment_active;
extern int tcc_exit_status;

#define MAX_OPEN_FILES 8u

typedef struct {
    int used;
    int writable;
    unsigned char *data;
    unsigned int size;
    unsigned int position;
    char path[RAMFS_PATH_MAX];
} baremetal_file;

static baremetal_file open_files[MAX_OPEN_FILES];
static unsigned char *heap_current;
char *environ[] = { (char *)0 };

static int normalize_path(const char *input, char output[RAMFS_PATH_MAX])
{
    unsigned int input_position = 0u;
    unsigned int output_position = 0u;

    if (input == (const char *)0 || *input == '\0')
        return 0;
    if (*input != '/')
        output[output_position++] = '/';
    while (input[input_position] != '\0') {
        if (output_position + 1u >= RAMFS_PATH_MAX)
            return 0;
        output[output_position++] = input[input_position++];
    }
    output[output_position] = '\0';
    return output_position > 1u;
}

static baremetal_file *file_from_descriptor(int file)
{
    unsigned int index = (unsigned int)(file - 3);

    if (file < 3 || index >= MAX_OPEN_FILES || !open_files[index].used)
        return (baremetal_file *)0;
    return &open_files[index];
}

static int allocate_descriptor(baremetal_file **result)
{
    unsigned int index;

    for (index = 0u; index < MAX_OPEN_FILES; index++) {
        if (!open_files[index].used) {
            open_files[index].used = 1;
            open_files[index].writable = 0;
            open_files[index].data = (unsigned char *)0;
            open_files[index].size = 0u;
            open_files[index].position = 0u;
            open_files[index].path[0] = '\0';
            *result = &open_files[index];
            return (int)index + 3;
        }
    }
    errno = EMFILE;
    return -1;
}

int _write(int file, char *data, int length)
{
    baremetal_file *output;
    unsigned int new_size;

    if (length < 0) {
        errno = EINVAL;
        return -1;
    }
    if (file >= 0 && file <= 2) {
        int index;
        for (index = 0; index < length; index++)
            putch(data[index]);
        return length;
    }

    output = file_from_descriptor(file);
    if (output == (baremetal_file *)0) {
        errno = EBADF;
        return -1;
    }
    if (!output->writable) {
        errno = EACCES;
        return -1;
    }
    if ((unsigned int)length > RAMFS_FILE_MAX - output->position) {
        errno = ENOSPC;
        return -1;
    }

    new_size = output->position + (unsigned int)length;
    for (unsigned int index = 0u; index < (unsigned int)length; index++)
        output->data[output->position + index] = (unsigned char)data[index];
    output->position = new_size;
    if (new_size > output->size)
        output->size = new_size;
    if (ramfs_write(output->path, output->data, output->size) != RAMFS_OK) {
        errno = EIO;
        return -1;
    }
    return length;
}

void *_sbrk(ptrdiff_t increment)
{
    unsigned char *previous;

    if (heap_current == (unsigned char *)0)
        heap_current = _heap_start;
    previous = heap_current;

    if (increment >= 0) {
        if ((size_t)increment > (size_t)(_heap_end - heap_current)) {
            errno = ENOMEM;
            return (void *)-1;
        }
    } else if ((size_t)(-increment) > (size_t)(heap_current - _heap_start)) {
        errno = ENOMEM;
        return (void *)-1;
    }

    heap_current += increment;
    return previous;
}

int _gettimeofday(struct timeval *time_value, void *timezone)
{
    unsigned int milliseconds = timer_read_ms();

    (void)timezone;
    if (time_value != (struct timeval *)0) {
        time_value->tv_sec = (time_t)(milliseconds / 1000u);
        time_value->tv_usec = (suseconds_t)((milliseconds % 1000u) * 1000u);
    }
    return 0;
}

int _open(const char *path, int flags, int mode)
{
    char normalized[RAMFS_PATH_MAX];
    romfs_file rom_file;
    ramfs_file ram_file;
    baremetal_file *file;
    unsigned int index;
    int descriptor;
    int writable = (flags & O_ACCMODE) != O_RDONLY;

    (void)mode;
    if (!normalize_path(path, normalized)) {
        errno = ENOENT;
        return -1;
    }

    if (romfs_open(normalized, &rom_file) == 0) {
        if (writable || (flags & (O_CREAT | O_TRUNC))) {
            errno = EACCES;
            return -1;
        }
        descriptor = allocate_descriptor(&file);
        if (descriptor < 0)
            return -1;
        file->data = (unsigned char *)rom_file.data;
        file->size = rom_file.size;
        return descriptor;
    }

    if (ramfs_open(normalized, &ram_file) != RAMFS_OK) {
        if ((flags & O_CREAT) == 0 ||
            ramfs_create(normalized, 0) != RAMFS_OK ||
            ramfs_open(normalized, &ram_file) != RAMFS_OK) {
            errno = ENOENT;
            return -1;
        }
    }
    if (ram_file.state != RAMFS_STATE_FILE) {
        errno = EISDIR;
        return -1;
    }
    if ((flags & O_TRUNC) && writable &&
        ramfs_write(normalized, (const unsigned char *)"", 0u) != RAMFS_OK) {
        errno = EIO;
        return -1;
    }

    descriptor = allocate_descriptor(&file);
    if (descriptor < 0)
        return -1;
    file->data = ram_file.data;
    file->writable = writable;
    file->size = (flags & O_TRUNC) && writable ? 0u : ram_file.size;
    file->position = (flags & O_APPEND) ? file->size : 0u;
    for (index = 0u; normalized[index] != '\0'; index++)
        file->path[index] = normalized[index];
    file->path[index] = '\0';
    return descriptor;
}

int _unlink(const char *path)
{
    char normalized[RAMFS_PATH_MAX];

    if (!normalize_path(path, normalized)) {
        errno = ENOENT;
        return -1;
    }
    if (ramfs_remove(normalized) != RAMFS_OK) {
        errno = ENOENT;
        return -1;
    }
    return 0;
}

int _close(int file)
{
    baremetal_file *closed;

    if (file >= 0 && file <= 2)
        return 0;
    closed = file_from_descriptor(file);
    if (closed == (baremetal_file *)0) {
        errno = EBADF;
        return -1;
    }
    closed->used = 0;
    return 0;
}

int _read(int file, char *data, int length)
{
    baremetal_file *input = file_from_descriptor(file);
    unsigned int remaining;
    unsigned int count;

    if (input == (baremetal_file *)0 || length < 0) {
        errno = EBADF;
        return -1;
    }
    remaining = input->size - input->position;
    count = (unsigned int)length < remaining ? (unsigned int)length : remaining;
    for (unsigned int index = 0u; index < count; index++)
        data[index] = (char)input->data[input->position + index];
    input->position += count;
    return (int)count;
}

int _lseek(int file, int offset, int direction)
{
    baremetal_file *file_data = file_from_descriptor(file);
    long base;
    long target;

    if (file_data == (baremetal_file *)0) {
        errno = EBADF;
        return -1;
    }
    base = direction == SEEK_SET ? 0L :
           (direction == SEEK_CUR ? (long)file_data->position :
           (direction == SEEK_END ? (long)file_data->size : -1L));
    if (base < 0L) {
        errno = EINVAL;
        return -1;
    }
    target = base + (long)offset;
    if (target < 0L || (unsigned long)target > RAMFS_FILE_MAX) {
        errno = EINVAL;
        return -1;
    }
    file_data->position = (unsigned int)target;
    return (int)target;
}

int _fstat(int file, struct stat *information)
{
    baremetal_file *file_data;

    if (information == (struct stat *)0) {
        errno = EFAULT;
        return -1;
    }
    if (file >= 0 && file <= 2) {
        information->st_mode = S_IFCHR;
        information->st_size = 0;
        return 0;
    }
    file_data = file_from_descriptor(file);
    if (file_data == (baremetal_file *)0) {
        errno = EBADF;
        return -1;
    }
    information->st_mode = S_IFREG;
    information->st_size = (off_t)file_data->size;
    return 0;
}

int _isatty(int file)
{
    return file >= 0 && file <= 2;
}

int _getpid(void)
{
    return 1;
}

int _kill(int pid, int signal)
{
    (void)pid;
    (void)signal;
    errno = EINVAL;
    return -1;
}

void tcc_baremetal_icache_sync(void)
{
    *(volatile unsigned int *)0x00500010u = 1u;
}

void exit(int status)
{
    tcc_exit_status = status;
    fflush(NULL);
    if (tcc_exit_environment_active) {
        tcc_exit_environment_active = 0;
        longjmp(tcc_exit_environment, 1);
    }
    for (;;) {
    }
}

void _exit(int status)
{
    exit(status);
    for (;;) {
    }
}
