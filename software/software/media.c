#include "media.h"
#include "flash_blob.h"
#include "flash_layout.h"

#define MEDIA_TYPE_COUNT 3u
#define MEDIA_STAGING_ADDRESS 0x17800000u
#define MEDIA_PACK_MAGIC 0x4d444c31u
#define MEDIA_PACK_HEADER_SIZE 16u
#define MEDIA_PACK_ENTRY_SIZE 48u
#define MEDIA_PACK_DATA_OFFSET \
    (MEDIA_PACK_HEADER_SIZE + MEDIA_MAX_PER_TYPE * MEDIA_PACK_ENTRY_SIZE)

typedef struct {
    media_item item;
    int used;
} media_slot;

static media_slot slots[MEDIA_TYPE_COUNT][MEDIA_MAX_PER_TYPE];

static unsigned int text_length(const char *text)
{
    unsigned int length = 0u;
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

static int type_index(unsigned int type)
{
    if (type == MEDIA_TYPE_WAV)
        return 0;
    if (type == MEDIA_TYPE_MP3)
        return 1;
    if (type == MEDIA_TYPE_RLV)
        return 2;
    return -1;
}

static unsigned int type_base(unsigned int type)
{
    if (type == MEDIA_TYPE_WAV)
        return 0x11000000u;
    if (type == MEDIA_TYPE_MP3)
        return 0x15000000u;
    /* Persistent RLV slots occupy 0x11800000-0x11ffffff.  This leaves
       0x12000000-0x13ffffff as one contiguous 32 MiB volatile video area. */
    return 0x11800000u;
}

static void flash_config(unsigned int type, unsigned int *base,
                         unsigned int *capacity, unsigned int *library_magic,
                         unsigned int *legacy_magic)
{
    if (type == MEDIA_TYPE_WAV) {
        *base = FLASH_WAV_BASE;
        *capacity = FLASH_WAV_CAPACITY;
        *library_magic = FLASH_MAGIC_WAV_LIBRARY;
        *legacy_magic = FLASH_MAGIC_WAV;
    } else if (type == MEDIA_TYPE_MP3) {
        *base = FLASH_MP3_BASE;
        *capacity = FLASH_MP3_CAPACITY;
        *library_magic = FLASH_MAGIC_MP3_LIBRARY;
        *legacy_magic = FLASH_MAGIC_MP3;
    } else {
        *base = FLASH_RLV_BASE;
        *capacity = FLASH_RLV_CAPACITY;
        *library_magic = FLASH_MAGIC_RLV_LIBRARY;
        *legacy_magic = FLASH_MAGIC_RLV;
    }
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

static void copy_bytes(unsigned char *destination,
                       const unsigned char *source, unsigned int size)
{
    unsigned int index;
    for (index = 0u; index < size; index++)
        destination[index] = source[index];
}

static void clear_type(int index)
{
    unsigned int slot;
    for (slot = 0u; slot < MEDIA_MAX_PER_TYPE; slot++)
        slots[index][slot].used = 0;
}

unsigned int media_count(unsigned int type)
{
    int index = type_index(type);
    unsigned int slot;
    unsigned int count = 0u;

    if (index < 0)
        return 0u;
    for (slot = 0u; slot < MEDIA_MAX_PER_TYPE; slot++) {
        if (slots[index][slot].used)
            count++;
    }
    return count;
}

int media_stat(unsigned int type, unsigned int index, media_item *item)
{
    int group = type_index(type);
    unsigned int slot;
    unsigned int seen = 0u;

    if (group < 0 || item == 0)
        return MEDIA_ERROR;
    for (slot = 0u; slot < MEDIA_MAX_PER_TYPE; slot++) {
        if (!slots[group][slot].used)
            continue;
        if (seen == index) {
            *item = slots[group][slot].item;
            return MEDIA_OK;
        }
        seen++;
    }
    return MEDIA_ERROR;
}

int media_create(unsigned int type, const char *name, unsigned int size,
                 unsigned int *address, unsigned int *slot)
{
    int group = type_index(type);
    unsigned int current;
    unsigned int length;
    unsigned int used;
    unsigned int capacity;
    int free_slot = -1;

    if (group < 0 || name == 0 || address == 0 || slot == 0 ||
        size == 0u || size > MEDIA_SLOT_CAPACITY)
        return MEDIA_ERROR;

    length = text_length(name);
    if (length == 0u || length >= MEDIA_NAME_MAX)
        return MEDIA_ERROR;
    for (current = 0u; current < length; current++) {
        unsigned char ch = (unsigned char)name[current];
        if (ch < 32u || ch > 126u || ch == (unsigned char)'/')
            return MEDIA_ERROR;
    }

    if (media_usage(type, &used, &capacity) != MEDIA_OK ||
        used > capacity || size > capacity - used)
        return MEDIA_FULL;

    for (current = 0u; current < MEDIA_MAX_PER_TYPE; current++) {
        if (slots[group][current].used) {
            unsigned int left = 0u;
            while (name[left] != '\0' &&
                   slots[group][current].item.name[left] == name[left])
                left++;
            if (name[left] == '\0' &&
                slots[group][current].item.name[left] == '\0')
                return MEDIA_FULL;
        } else if (free_slot < 0) {
            free_slot = (int)current;
        }
    }

    if (free_slot < 0)
        return MEDIA_FULL;

    current = (unsigned int)free_slot;
    slots[group][current].item.type = type;
    slots[group][current].item.size = size;
    slots[group][current].item.address = type_base(type) +
                                         current * MEDIA_SLOT_CAPACITY;
    slots[group][current].item.slot = current;
    copy_text(slots[group][current].item.name, name);
    slots[group][current].used = 1;
    *address = slots[group][current].item.address;
    *slot = current;
    return MEDIA_OK;
}

void media_abort(unsigned int type, unsigned int slot)
{
    int group = type_index(type);
    if (group >= 0 && slot < MEDIA_MAX_PER_TYPE)
        slots[group][slot].used = 0;
}

int media_remove(unsigned int type, unsigned int index)
{
    media_item item;
    if (media_stat(type, index, &item) != MEDIA_OK)
        return MEDIA_ERROR;
    media_abort(type, item.slot);
    return MEDIA_OK;
}

unsigned int media_free_slots(unsigned int type)
{
    unsigned int count = media_count(type);
    return count < MEDIA_MAX_PER_TYPE ? MEDIA_MAX_PER_TYPE - count : 0u;
}

int media_usage(unsigned int type, unsigned int *used,
                unsigned int *capacity)
{
    int group = type_index(type);
    unsigned int base;
    unsigned int library_magic;
    unsigned int legacy_magic;
    unsigned int slot;
    unsigned int total = MEDIA_PACK_DATA_OFFSET;

    if (group < 0 || used == 0 || capacity == 0)
        return MEDIA_ERROR;
    flash_config(type, &base, capacity, &library_magic, &legacy_magic);
    *capacity -= 0x1000u;
    for (slot = 0u; slot < MEDIA_MAX_PER_TYPE; slot++) {
        if (slots[group][slot].used)
            total += slots[group][slot].item.size;
    }
    *used = total;
    return MEDIA_OK;
}

int media_save(unsigned int type)
{
    int group = type_index(type);
    unsigned char *staging = (unsigned char *)MEDIA_STAGING_ADDRESS;
    unsigned int base;
    unsigned int capacity;
    unsigned int library_magic;
    unsigned int legacy_magic;
    unsigned int slot;
    unsigned int count = 0u;
    unsigned int data_offset = MEDIA_PACK_DATA_OFFSET;

    if (group < 0)
        return FLASH_BLOB_ERROR;
    flash_config(type, &base, &capacity, &library_magic, &legacy_magic);

    for (slot = 0u; slot < MEDIA_MAX_PER_TYPE; slot++) {
        media_item *item;
        unsigned char *entry;
        unsigned int name_length;

        if (!slots[group][slot].used)
            continue;
        item = &slots[group][slot].item;
        if (item->size > capacity - 0x1000u ||
            data_offset > capacity - 0x1000u - item->size)
            return FLASH_BLOB_ERROR;

        entry = staging + MEDIA_PACK_HEADER_SIZE +
                count * MEDIA_PACK_ENTRY_SIZE;
        store32(entry, item->size);
        store32(entry + 4u, data_offset);
        name_length = text_length(item->name);
        store32(entry + 8u, name_length);
        store32(entry + 12u, 0u);
        copy_bytes(entry + 16u, (const unsigned char *)item->name,
                   name_length + 1u);
        copy_bytes(staging + data_offset,
                   (const unsigned char *)item->address, item->size);
        data_offset += item->size;
        count++;
    }

    store32(staging, MEDIA_PACK_MAGIC);
    store32(staging + 4u, count);
    store32(staging + 8u, data_offset - MEDIA_PACK_DATA_OFFSET);
    store32(staging + 12u, 0u);
    return flash_blob_save(base, capacity, library_magic, staging, data_offset);
}

static int unpack_library(int group, unsigned int actual_size)
{
    unsigned char *staging = (unsigned char *)MEDIA_STAGING_ADDRESS;
    unsigned int type = group == 0 ? MEDIA_TYPE_WAV :
                        (group == 1 ? MEDIA_TYPE_MP3 : MEDIA_TYPE_RLV);
    unsigned int count;
    unsigned int index;
    unsigned int expected_offset = MEDIA_PACK_DATA_OFFSET;

    if (actual_size < MEDIA_PACK_DATA_OFFSET ||
        load32(staging) != MEDIA_PACK_MAGIC)
        return FLASH_BLOB_ERROR;
    count = load32(staging + 4u);
    if (count > MEDIA_MAX_PER_TYPE ||
        load32(staging + 8u) != actual_size - MEDIA_PACK_DATA_OFFSET)
        return FLASH_BLOB_ERROR;

    clear_type(group);
    for (index = 0u; index < count; index++) {
        unsigned char *entry = staging + MEDIA_PACK_HEADER_SIZE +
                               index * MEDIA_PACK_ENTRY_SIZE;
        unsigned int size = load32(entry);
        unsigned int offset = load32(entry + 4u);
        unsigned int name_length = load32(entry + 8u);
        media_item *item = &slots[group][index].item;
        unsigned int char_index;

        if (size == 0u || size > MEDIA_SLOT_CAPACITY ||
            offset != expected_offset || offset > actual_size ||
            size > actual_size - offset || name_length == 0u ||
            name_length >= MEDIA_NAME_MAX || entry[16u + name_length] != 0u) {
            clear_type(group);
            return FLASH_BLOB_ERROR;
        }
        for (char_index = 0u; char_index < name_length; char_index++) {
            unsigned char ch = entry[16u + char_index];
            if (ch < 32u || ch > 126u || ch == (unsigned char)'/') {
                clear_type(group);
                return FLASH_BLOB_ERROR;
            }
        }

        item->type = type;
        item->size = size;
        item->address = type_base(type) + index * MEDIA_SLOT_CAPACITY;
        item->slot = index;
        copy_bytes((unsigned char *)item->name, entry + 16u, name_length + 1u);
        copy_bytes((unsigned char *)item->address, staging + offset, size);
        slots[group][index].used = 1;
        expected_offset += size;
    }
    return FLASH_BLOB_OK;
}

int media_restore(unsigned int type)
{
    int group = type_index(type);
    unsigned int base;
    unsigned int capacity;
    unsigned int library_magic;
    unsigned int legacy_magic;
    unsigned int actual_size = 0u;
    unsigned int address;
    unsigned int slot;
    const char *legacy_name = type == MEDIA_TYPE_WAV ? "music.wav" :
                              (type == MEDIA_TYPE_MP3 ? "music.mp3" :
                                                        "video.rlv");
    int status;
    int legacy_status;

    if (group < 0)
        return FLASH_BLOB_ERROR;
    flash_config(type, &base, &capacity, &library_magic, &legacy_magic);
    status = flash_blob_load(base, capacity, library_magic,
                             (unsigned char *)MEDIA_STAGING_ADDRESS,
                             capacity - 0x1000u, &actual_size);
    if (status == FLASH_BLOB_OK)
        return unpack_library(group, actual_size);

    /* Migrate the previous single-file format without discarding it. */
    legacy_status = flash_blob_load(base, capacity, legacy_magic,
                                    (unsigned char *)type_base(type),
                                    MEDIA_SLOT_CAPACITY, &actual_size);
    if (legacy_status != FLASH_BLOB_OK)
        return status == FLASH_BLOB_ERROR ? status : legacy_status;
    clear_type(group);
    if (media_create(type, legacy_name, actual_size, &address, &slot) != MEDIA_OK)
        return FLASH_BLOB_ERROR;
    return FLASH_BLOB_OK;
}
