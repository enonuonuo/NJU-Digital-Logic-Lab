#include "ramfs.h"
#include "timer.h"
#include "flash_blob.h"
#include "flash_layout.h"

#define DDR_STATUS       (*(volatile unsigned int *)0x00500000u)
#define RAMFS_BASE       0x14000000u
#define RAMFS_DATA_BASE  (RAMFS_BASE + 0x1000u)
#define RAMFS_MAGIC      0x52414d46u
#define RAMFS_SLOT_SIZE  RAMFS_FILE_MAX
#define RAMFS_IMAGE_SIZE (0x1000u + RAMFS_MAX_ENTRIES * RAMFS_SLOT_SIZE)

typedef struct {
    unsigned int magic;
    unsigned int magic_inverse;
    unsigned int count;
    unsigned int reserved;
} ramfs_header;

typedef struct {
    unsigned int state;
    unsigned int size;
    char path[RAMFS_PATH_MAX];
} ramfs_entry;

static ramfs_header *const header = (ramfs_header *)RAMFS_BASE;
static ramfs_entry *const entries = (ramfs_entry *)(RAMFS_BASE + 16u);
static unsigned char *const file_data = (unsigned char *)RAMFS_DATA_BASE;
static int initialized;

static int text_equal(const char *left, const char *right)
{
    while (*left != '\0' && *left == *right) {
        left++;
        right++;
    }

    return *left == *right;
}

static unsigned int text_length(const char *text)
{
    unsigned int length = 0;

    while (text[length] != '\0')
        length++;

    return length;
}

static void copy_text(char *destination, const char *source)
{
    while (*source != '\0') {
        *destination = *source;
        destination++;
        source++;
    }

    *destination = '\0';
}

static int valid_path(const char *path)
{
    unsigned int index;
    unsigned int length;

    if (path == 0 || path[0] != '/' || path[1] == '\0')
        return 0;

    length = text_length(path);
    if (length >= RAMFS_PATH_MAX || path[length - 1u] == '/')
        return 0;

    for (index = 1u; index < length; index++) {
        if (path[index] == '/' && path[index - 1u] == '/')
            return 0;
        if ((unsigned char)path[index] < 32u ||
            (unsigned char)path[index] > 126u)
            return 0;
    }

    return 1;
}

static int find_index(const char *path)
{
    unsigned int index;

    for (index = 0u; index < RAMFS_MAX_ENTRIES; index++) {
        if (entries[index].state != 0u &&
            text_equal(entries[index].path, path))
            return (int)index;
    }

    return -1;
}

static unsigned char *entry_data(unsigned int index)
{
    return file_data + index * RAMFS_SLOT_SIZE;
}

static int parent_exists(const char *path)
{
    unsigned int length = text_length(path);
    unsigned int slash = length;
    char parent[RAMFS_PATH_MAX];
    unsigned int index;
    int parent_index;

    while (slash != 0u && path[slash] != '/')
        slash--;

    if (slash == 0u)
        return 1;

    for (index = 0u; index < slash; index++)
        parent[index] = path[index];
    parent[slash] = '\0';

    parent_index = find_index(parent);
    return parent_index >= 0 &&
           entries[(unsigned int)parent_index].state == RAMFS_STATE_DIRECTORY;
}

int ramfs_init(void)
{
    unsigned int start;
    unsigned int index;

    if (initialized)
        return RAMFS_OK;

    start = timer_read_ms();
    while ((DDR_STATUS & 1u) == 0u) {
        if (timer_read_ms() - start >= 2000u)
            return RAMFS_NOT_READY;
    }

    if (header->magic != RAMFS_MAGIC ||
        header->magic_inverse != ~RAMFS_MAGIC) {
        header->count = 0u;
        for (index = 0u; index < RAMFS_MAX_ENTRIES; index++) {
            entries[index].state = 0u;
            entries[index].size = 0u;
            entries[index].path[0] = '\0';
        }
        header->reserved = 0u;
        header->magic_inverse = ~RAMFS_MAGIC;
        header->magic = RAMFS_MAGIC;
    }

    initialized = 1;
    return RAMFS_OK;
}

unsigned int ramfs_count(void)
{
    if (ramfs_init() != RAMFS_OK)
        return 0u;

    return header->count;
}

int ramfs_stat(unsigned int index, ramfs_file *file)
{
    unsigned int current;
    unsigned int seen = 0u;

    if (file == 0 || ramfs_init() != RAMFS_OK)
        return RAMFS_ERROR;

    for (current = 0u; current < RAMFS_MAX_ENTRIES; current++) {
        if (entries[current].state == 0u)
            continue;

        if (seen == index) {
            file->path = entries[current].path;
            file->data = entries[current].state == RAMFS_STATE_FILE ?
                         entry_data(current) : (unsigned char *)0;
            file->size = entries[current].size;
            file->state = entries[current].state;
            return RAMFS_OK;
        }
        seen++;
    }

    return RAMFS_ERROR;
}

int ramfs_open(const char *path, ramfs_file *file)
{
    int index;

    if (path == 0 || file == 0 || ramfs_init() != RAMFS_OK)
        return RAMFS_ERROR;

    index = find_index(path);
    if (index < 0)
        return RAMFS_ERROR;

    file->path = entries[(unsigned int)index].path;
    file->data = entries[(unsigned int)index].state == RAMFS_STATE_FILE ?
                 entry_data((unsigned int)index) : (unsigned char *)0;
    file->size = entries[(unsigned int)index].size;
    file->state = entries[(unsigned int)index].state;
    return RAMFS_OK;
}

int ramfs_create(const char *path, int directory)
{
    int free_index = -1;
    unsigned int index;

    if (ramfs_init() != RAMFS_OK)
        return RAMFS_NOT_READY;
    if (!valid_path(path))
        return RAMFS_ERROR;
    if (find_index(path) >= 0)
        return RAMFS_EXISTS;
    if (!parent_exists(path))
        return RAMFS_NO_PARENT;

    for (index = 0u; index < RAMFS_MAX_ENTRIES; index++) {
        if (entries[index].state == 0u) {
            free_index = (int)index;
            break;
        }
    }

    if (free_index < 0)
        return RAMFS_FULL;

    entries[(unsigned int)free_index].size = 0u;
    copy_text(entries[(unsigned int)free_index].path, path);
    entries[(unsigned int)free_index].state = directory ?
        RAMFS_STATE_DIRECTORY : RAMFS_STATE_FILE;
    header->count++;
    return RAMFS_OK;
}

int ramfs_write(const char *path, const unsigned char *data,
                unsigned int size)
{
    int index;
    unsigned int position;
    unsigned char *destination;

    if (ramfs_init() != RAMFS_OK)
        return RAMFS_NOT_READY;
    if (data == 0 || size > RAMFS_FILE_MAX)
        return RAMFS_ERROR;

    index = find_index(path);
    if (index < 0 || entries[(unsigned int)index].state != RAMFS_STATE_FILE)
        return RAMFS_ERROR;

    destination = entry_data((unsigned int)index);
    for (position = 0u; position < size; position++)
        destination[position] = data[position];

    entries[(unsigned int)index].size = size;
    return RAMFS_OK;
}

int ramfs_remove(const char *path)
{
    int index;
    unsigned int current;
    unsigned int path_length;

    if (ramfs_init() != RAMFS_OK)
        return RAMFS_NOT_READY;
    if (!valid_path(path))
        return RAMFS_ERROR;

    index = find_index(path);
    if (index < 0)
        return RAMFS_ERROR;

    if (entries[(unsigned int)index].state == RAMFS_STATE_DIRECTORY) {
        path_length = text_length(path);
        for (current = 0u; current < RAMFS_MAX_ENTRIES; current++) {
            if (entries[current].state != 0u &&
                text_length(entries[current].path) > path_length &&
                entries[current].path[path_length] == '/') {
                unsigned int position;
                int child = 1;

                for (position = 0u; position < path_length; position++) {
                    if (entries[current].path[position] != path[position]) {
                        child = 0;
                        break;
                    }
                }

                if (child)
                    return RAMFS_ERROR;
            }
        }
    }

    entries[(unsigned int)index].state = 0u;
    entries[(unsigned int)index].size = 0u;
    entries[(unsigned int)index].path[0] = '\0';
    header->count--;
    return RAMFS_OK;
}

int ramfs_exists(const char *path)
{
    if (path == 0 || ramfs_init() != RAMFS_OK)
        return 0;

    return find_index(path) >= 0;
}

int ramfs_is_dir(const char *path)
{
    int index;

    if (path == 0 || ramfs_init() != RAMFS_OK)
        return 0;

    index = find_index(path);
    return index >= 0 &&
           entries[(unsigned int)index].state == RAMFS_STATE_DIRECTORY;
}

int ramfs_save_flash(void)
{
    if (ramfs_init() != RAMFS_OK)
        return FLASH_BLOB_ERROR;

    return flash_blob_save(FLASH_RAMFS_BASE, FLASH_RAMFS_CAPACITY,
                           FLASH_MAGIC_RAMFS, (unsigned char *)RAMFS_BASE,
                           RAMFS_IMAGE_SIZE);
}

int ramfs_load_flash(void)
{
    unsigned int actual_size = 0u;
    int status;

    if (ramfs_init() != RAMFS_OK)
        return FLASH_BLOB_ERROR;

    status = flash_blob_load(FLASH_RAMFS_BASE, FLASH_RAMFS_CAPACITY,
                             FLASH_MAGIC_RAMFS, (unsigned char *)RAMFS_BASE,
                             RAMFS_IMAGE_SIZE, &actual_size);
    if (status != FLASH_BLOB_OK)
        return status;
    if (actual_size != RAMFS_IMAGE_SIZE ||
        header->magic != RAMFS_MAGIC ||
        header->magic_inverse != ~RAMFS_MAGIC ||
        header->count > RAMFS_MAX_ENTRIES)
        return FLASH_BLOB_ERROR;

    initialized = 1;
    return FLASH_BLOB_OK;
}

int ramfs_selftest(void)
{
    static const unsigned char sample[] = "RAMFS read/write test\n";
    ramfs_file file;
    unsigned int index;
    int status;

    status = ramfs_init();
    if (status != RAMFS_OK)
        return 1;
    if (ramfs_exists("/fstest") || ramfs_exists("/fstest/check.txt"))
        return 2;
    if (ramfs_create("/fstest", 1) != RAMFS_OK)
        return 3;
    if (!ramfs_is_dir("/fstest"))
        return 4;
    if (ramfs_create("/fstest/check.txt", 0) != RAMFS_OK)
        return 5;
    if (ramfs_write("/fstest/check.txt", sample,
                    (unsigned int)(sizeof(sample) - 1u)) != RAMFS_OK)
        return 6;
    if (ramfs_open("/fstest/check.txt", &file) != RAMFS_OK)
        return 7;
    if (file.size != (unsigned int)(sizeof(sample) - 1u))
        return 8;

    for (index = 0u; index < file.size; index++) {
        if (file.data[index] != sample[index])
            return 9;
    }

    if (ramfs_remove("/fstest") == RAMFS_OK)
        return 10;
    if (ramfs_remove("/fstest/check.txt") != RAMFS_OK)
        return 11;
    if (ramfs_exists("/fstest/check.txt"))
        return 12;
    if (ramfs_remove("/fstest") != RAMFS_OK)
        return 13;
    if (ramfs_exists("/fstest"))
        return 14;

    return 0;
}
