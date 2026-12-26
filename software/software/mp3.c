#include "mp3.h"
#include "mp3dec.h"
#include "uart_stream.h"
#include "timer.h"
#include "music.h"
#include "flash_blob.h"
#include "flash_layout.h"
#include "media.h"
#include "sys.h"

#define MP3_PCM_ADDRESS     0x16000000u
#define MP3_PCM_CAPACITY    0x01000000u
#define MP3_TABLES_ADDRESS  0x17000000u
#define MP3_TABLES_CAPACITY 0x00100000u
#define DDR_STATUS          (*(volatile unsigned int *)0x00500000u)

static short decode_buffer[MAX_NCHAN * MAX_NGRAN * MAX_NSAMP]
    __attribute__((section(".mp3_bss"), aligned(4)));
static unsigned int tables_size;
static unsigned int pcm_frames;
static unsigned int pcm_rate;
static unsigned int decode_seconds;
static int tables_valid;
static int pcm_valid;
static int decoder_error;
static int decode_active;
static int decode_channels;
static unsigned int decode_start_ms;
static HMP3Decoder active_decoder;
static unsigned char *decode_read_pointer;
static int decode_bytes_left;
static int current_index = -1;
static unsigned int current_address;
static unsigned int current_size;
static char current_name[MEDIA_NAME_MAX] = "No MP3 selected";

static void copy_name(const char *name)
{
    unsigned int index = 0u;
    while (index + 1u < MEDIA_NAME_MAX && name[index] != '\0') {
        current_name[index] = name[index];
        index++;
    }
    current_name[index] = '\0';
}

static int receive_to_ddr(unsigned int address, unsigned int capacity,
                          unsigned int size)
{
    volatile unsigned char *destination = (volatile unsigned char *)address;
    unsigned int received = 0u;
    unsigned int start_ms;
    unsigned int last_byte_ms;
    int status = MP3_OK;

    if (size == 0u || size > capacity)
        return MP3_LOAD_BAD_SIZE;
    if ((DDR_STATUS & 1u) == 0u)
        return MP3_LOAD_DDR;

    uart_stream_begin();
    start_ms = timer_read_ms();
    last_byte_ms = start_ms;
    while (received < size) {
        unsigned char value;
        unsigned int now;
        music_tick();
        now = timer_read_ms();

        if (uart_stream_read(&value)) {
            destination[received] = value;
            received++;
            last_byte_ms = now;
        } else if ((received == 0u && now - start_ms > 30000u) ||
                   (received != 0u && now - last_byte_ms > 10000u)) {
            status = MP3_LOAD_TIMEOUT;
            break;
        }
        if (uart_stream_overflowed()) {
            status = MP3_LOAD_OVERFLOW;
            break;
        }
    }
    uart_stream_end();
    return status;
}

int mp3_tables_uart_load(unsigned int size)
{
    int status;

    mp3_cancel_decode();
    tables_valid = 0;
    pcm_valid = 0;
    status = receive_to_ddr(MP3_TABLES_ADDRESS, MP3_TABLES_CAPACITY, size);
    if (status == MP3_OK) {
        tables_size = size;
        tables_valid = 1;
    }
    return status;
}

static void select_item(const media_item *item, int index)
{
    current_index = index;
    current_address = item->address;
    current_size = item->size;
    copy_name(item->name);
    pcm_valid = 0;
}

int mp3_uart_load(unsigned int size, const char *name)
{
    unsigned char *file;
    unsigned int address;
    unsigned int slot;
    unsigned int index;
    int status;

    if (name == 0)
        name = "music.mp3";
    status = media_create(MEDIA_TYPE_MP3, name, size, &address, &slot);
    if (status != MEDIA_OK)
        return size == 0u || size > MEDIA_SLOT_CAPACITY ?
               MP3_LOAD_BAD_SIZE : MP3_LOAD_FULL;

    file = (unsigned char *)address;
    status = receive_to_ddr(address, MEDIA_SLOT_CAPACITY, size);
    if (status != MP3_OK) {
        media_abort(MEDIA_TYPE_MP3, slot);
        return status;
    }
    if (MP3FindSyncWord(file, (int)size) < 0) {
        media_abort(MEDIA_TYPE_MP3, slot);
        return MP3_LOAD_FORMAT;
    }

    for (index = 0u; index < media_count(MEDIA_TYPE_MP3); index++) {
        media_item item;
        if (media_stat(MEDIA_TYPE_MP3, index, &item) == MEDIA_OK &&
            item.slot == slot) {
            select_item(&item, (int)index);
            break;
        }
    }
    return MP3_OK;
}

int mp3_save_tables_flash(void)
{
    if (!tables_valid)
        return FLASH_BLOB_EMPTY;
    return flash_blob_save(FLASH_MP3_TABLES_BASE, FLASH_MP3_TABLES_CAPACITY,
                           FLASH_MAGIC_MP3_TABLES,
                           (const unsigned char *)MP3_TABLES_ADDRESS,
                           tables_size);
}

int mp3_restore_tables_flash(void)
{
    unsigned int actual_size = 0u;
    int status;

    mp3_cancel_decode();
    status = flash_blob_load(
        FLASH_MP3_TABLES_BASE, FLASH_MP3_TABLES_CAPACITY,
        FLASH_MAGIC_MP3_TABLES, (unsigned char *)MP3_TABLES_ADDRESS,
        MP3_TABLES_CAPACITY, &actual_size);

    if (status == FLASH_BLOB_OK) {
        tables_size = actual_size;
        tables_valid = 1;
    }
    return status;
}

int mp3_save_flash(void)
{
    return media_save(MEDIA_TYPE_MP3);
}

int mp3_restore_flash(void)
{
    int status;

    mp3_cancel_decode();
    status = media_restore(MEDIA_TYPE_MP3);
    unsigned int index = 0u;

    current_index = -1;
    pcm_valid = 0;
    if (status != FLASH_BLOB_OK)
        return status;
    while (index < media_count(MEDIA_TYPE_MP3)) {
        media_item item;
        if (media_stat(MEDIA_TYPE_MP3, index, &item) != MEDIA_OK ||
            MP3FindSyncWord((unsigned char *)item.address,
                            (int)item.size) < 0) {
            media_remove(MEDIA_TYPE_MP3, index);
            continue;
        }
        index++;
    }
    if (media_count(MEDIA_TYPE_MP3) != 0u) {
        media_item item;
        if (media_stat(MEDIA_TYPE_MP3, 0u, &item) == MEDIA_OK)
            select_item(&item, 0);
    }
    return status;
}

static int append_pcm(const short *samples, int sample_count, int channels)
{
    volatile unsigned char *output = (volatile unsigned char *)MP3_PCM_ADDRESS;
    int frames = sample_count / channels;
    int index;

    if (frames <= 0 || (unsigned int)frames >
        (MP3_PCM_CAPACITY / 2u) - pcm_frames)
        return MP3_LOAD_CAPACITY;

    for (index = 0; index < frames; index++) {
        int sample = samples[index * channels];
        unsigned int encoded;

        if (channels == 2)
            sample = (sample + samples[index * 2 + 1]) / 2;
        encoded = (unsigned int)sample & 0xffffu;
        output[(pcm_frames + (unsigned int)index) * 2u] =
            (unsigned char)encoded;
        output[(pcm_frames + (unsigned int)index) * 2u + 1u] =
            (unsigned char)(encoded >> 8);
    }
    pcm_frames += (unsigned int)frames;
    return MP3_OK;
}

void mp3_cancel_decode(void)
{
    if (decode_active) {
        MP3FreeDecoder(active_decoder);
        active_decoder = (HMP3Decoder)0;
        decode_active = 0;
    }
}

int mp3_is_decoding(void)
{
    return decode_active;
}

const char *mp3_selected_name(void)
{
    return current_name;
}

int mp3_decode_and_play(void)
{
    if (!tables_valid)
        return MP3_LOAD_NO_TABLES;
    if (current_index < 0 || current_size == 0u)
        return MP3_LOAD_FORMAT;
    if ((DDR_STATUS & 1u) == 0u)
        return MP3_LOAD_DDR;

    mp3_cancel_decode();
    music_set_playing(0);
    pcm_valid = 0;
    pcm_frames = 0u;
    pcm_rate = 0u;
    decoder_error = 0;
    decode_channels = 0;
    active_decoder = MP3InitDecoder();
    if (active_decoder == (HMP3Decoder)0)
        return MP3_LOAD_DECODE;

    decode_read_pointer = (unsigned char *)current_address;
    decode_bytes_left = (int)current_size;
    decode_start_ms = timer_read_ms();
    decode_active = 1;
    return MP3_OK;
}

void mp3_decode_tick(void)
{
    MP3FrameInfo info;
    int offset;
    int status;
    int finished = 0;

    if (!decode_active)
        return;

    offset = MP3FindSyncWord(decode_read_pointer, decode_bytes_left);
    if (offset < 0) {
        finished = 1;
    } else {
        decode_read_pointer += offset;
        decode_bytes_left -= offset;
        status = MP3Decode(active_decoder, &decode_read_pointer,
                           &decode_bytes_left, decode_buffer, 0);
        if (status == ERR_MP3_INDATA_UNDERFLOW) {
            finished = 1;
        } else if (status == ERR_MP3_MAINDATA_UNDERFLOW) {
            return;
        } else if (status != ERR_MP3_NONE) {
            decoder_error = status;
            finished = 1;
        } else {
            MP3GetLastFrameInfo(active_decoder, &info);
            if (info.bitsPerSample != 16 || info.samprate < 4000 ||
                info.samprate > 48000 ||
                (info.nChans != 1 && info.nChans != 2) ||
                info.outputSamps <= 0 ||
                info.outputSamps % info.nChans != 0) {
                decoder_error = ERR_MP3_INVALID_FRAMEHEADER;
                finished = 1;
            } else if (pcm_rate == 0u) {
                pcm_rate = (unsigned int)info.samprate;
                decode_channels = info.nChans;
            } else if (pcm_rate != (unsigned int)info.samprate ||
                       decode_channels != info.nChans) {
                decoder_error = ERR_MP3_INVALID_FRAMEHEADER;
                finished = 1;
            } else {
                status = append_pcm(decode_buffer, info.outputSamps,
                                    info.nChans);
                if (status != MP3_OK) {
                    decoder_error = status;
                    finished = 1;
                }
            }
        }
    }

    if (!finished)
        return;

    MP3FreeDecoder(active_decoder);
    active_decoder = (HMP3Decoder)0;
    decode_active = 0;
    decode_seconds = (timer_read_ms() - decode_start_ms) / 1000u;
    if (pcm_frames == 0u || decoder_error != 0)
        return;

    {
        mp3_pcm_description description;
        description.data = (const volatile unsigned char *)MP3_PCM_ADDRESS;
        description.sample_rate = pcm_rate;
        description.frame_count = pcm_frames;
        description.name = current_name;
        music_use_mp3_pcm(&description);
    }
    pcm_valid = 1;
    music_set_playing(1);
}

int mp3_play_index(unsigned int index)
{
    media_item item;
    if (media_stat(MEDIA_TYPE_MP3, index, &item) != MEDIA_OK)
        return MP3_LOAD_FORMAT;
    if ((int)index == current_index && decode_active)
        return MP3_OK;
    if ((int)index == current_index && pcm_valid) {
        mp3_pcm_description description;
        mp3_cancel_decode();
        description.data = (const volatile unsigned char *)MP3_PCM_ADDRESS;
        description.sample_rate = pcm_rate;
        description.frame_count = pcm_frames;
        description.name = current_name;
        music_use_mp3_pcm(&description);
        music_set_playing(1);
        return MP3_OK;
    }
    select_item(&item, (int)index);
    return mp3_decode_and_play();
}

int mp3_current_index(void)
{
    return current_index;
}

void mp3_note_removed(unsigned int index)
{
    if (current_index == (int)index) {
        mp3_cancel_decode();
        current_index = -1;
        current_address = 0u;
        current_size = 0u;
        pcm_valid = 0;
        copy_name("No MP3 selected");
    } else if (current_index > (int)index) {
        current_index--;
    }
}

void mp3_print_info(void)
{
    putstr("MP3 tables: ");
    putstr(tables_valid ? "loaded, " : "not loaded, ");
    putuint(tables_size);
    putstr(" bytes\nMP3 library: ");
    putuint(media_count(MEDIA_TYPE_MP3));
    putstr(" / ");
    putuint(MEDIA_MAX_PER_TYPE);
    putstr(" files\nSelected: ");
    putstr(current_name);
    if (current_index >= 0) {
        putstr(", ");
        putuint(current_size);
        putstr(" bytes");
    }
    putstr("\nDecoded PCM: ");
    if (pcm_valid) {
        putuint(pcm_frames);
        putstr(" frames, ");
        putuint(pcm_rate);
        putstr(" Hz, decode time ");
        putuint(decode_seconds);
        putstr(" s\n");
    } else {
        putstr("not available\n");
    }
    if (decoder_error != 0) {
        putstr("Last decoder status: ");
        putint(decoder_error);
        putch('\n');
    }
}
