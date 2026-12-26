#ifndef LAB12_MEDIA_H
#define LAB12_MEDIA_H

#define MEDIA_TYPE_WAV  1u
#define MEDIA_TYPE_MP3  2u
#define MEDIA_TYPE_RLV  3u

#define MEDIA_MAX_PER_TYPE 4u
#define MEDIA_NAME_MAX     32u
#define MEDIA_SLOT_CAPACITY 0x00200000u

#define MEDIA_OK       0
#define MEDIA_ERROR   -1
#define MEDIA_FULL    -2

typedef struct {
    unsigned int type;
    unsigned int size;
    unsigned int address;
    unsigned int slot;
    char name[MEDIA_NAME_MAX];
} media_item;

unsigned int media_count(unsigned int type);
int media_stat(unsigned int type, unsigned int index, media_item *item);
int media_create(unsigned int type, const char *name, unsigned int size,
                 unsigned int *address, unsigned int *slot);
void media_abort(unsigned int type, unsigned int slot);
int media_remove(unsigned int type, unsigned int index);
unsigned int media_free_slots(unsigned int type);
int media_usage(unsigned int type, unsigned int *used,
                unsigned int *capacity);
int media_save(unsigned int type);
int media_restore(unsigned int type);

#endif
