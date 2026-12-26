#include "video.h"
#include "graphics.h"
#include "ui_theme.h"
#include "keyboard.h"
#include "timer.h"
#include "uart_stream.h"
#include "music.h"
#include "flash_blob.h"
#include "media.h"
#include "dma.h"
#include "sys.h"

#define DDR_STATUS         (*(volatile unsigned int *)0x00500000u)
#define RLV_HEADER_SIZE  32u
#define AV_HEADER_SIZE   32u
#define RLV1_WIDTH       160u
#define RLV1_HEIGHT      120u
#define RLV1_FRAME_BYTES 2400u
/* RLV2 rows exactly match the 1024-byte 1K framebuffer stride. */
#define RLV2_WIDTH         1024u
#define RLV2_WINDOW_HEIGHT 576u
#define RLV2_FULL_HEIGHT   768u
#define RLV1_X             272
#define RLV1_Y             164
#define VIDEO_Y            64
#define VIDEO_TEMP_ADDRESS  0x12000000u

static const volatile unsigned char *video_file;
static unsigned int video_file_size;
static unsigned int frame_count;
static unsigned int video_fps;
static unsigned int video_width;
static unsigned int video_height;
static unsigned int video_frame_bytes;
static unsigned int video_y;
static unsigned int frame_period_ms;
static unsigned int frame_index;
static unsigned int last_frame_ms;
static unsigned int next_frame_ms;
static unsigned int frame_time_accumulator;
static unsigned int dropped_frames;
static unsigned char decoded_frame[RLV1_FRAME_BYTES]
    __attribute__((section(".ddr_bss"), aligned(4)));
static int video_playing;
static int video_valid;
static int video_color;
static int dma_pending;
static int current_index = -1;
static int current_is_temp;
static int temp_valid;
static unsigned int temp_size;
static char temp_name[MEDIA_NAME_MAX];
static const volatile unsigned char *last_load_file;
static unsigned int last_load_size;
static const volatile unsigned char *audio_file;
static unsigned int audio_file_size;
static int audio_active;
static int loop_enabled = 1;
static char current_name[MEDIA_NAME_MAX] = "No video selected";

static unsigned int read16(const volatile unsigned char *data)
{
    return (unsigned int)data[0] | ((unsigned int)data[1] << 8);
}

static unsigned int read32(const volatile unsigned char *data)
{
    return (unsigned int)data[0] |
           ((unsigned int)data[1] << 8) |
           ((unsigned int)data[2] << 16) |
           ((unsigned int)data[3] << 24);
}

static int fourcc(const volatile unsigned char *data,
                  char a, char b, char c, char d)
{
    return data[0] == (unsigned char)a && data[1] == (unsigned char)b &&
           data[2] == (unsigned char)c && data[3] == (unsigned char)d;
}

static void copy_string(char *destination, const char *name)
{
    unsigned int index = 0u;
    while (index + 1u < MEDIA_NAME_MAX && name[index] != '\0') {
        destination[index] = name[index];
        index++;
    }
    destination[index] = '\0';
}

static void copy_name(const char *name)
{
    copy_string(current_name, name);
}

static int parse_rlv(const volatile unsigned char *file, unsigned int size)
{
    unsigned int count;
    unsigned int table_offset;
    unsigned int index;
    unsigned int previous_end = 0u;
    unsigned int width;
    unsigned int height;
    unsigned int expected_frame_bytes;
    int color;

    if (size < RLV_HEADER_SIZE + 8u)
        return 0;
    color = fourcc(file, 'R', 'L', 'V', '2');
    if (!color && !fourcc(file, 'R', 'L', 'V', '1'))
        return 0;
    width = read16(file + 4u);
    height = read16(file + 6u);
    if (color) {
        if (width != RLV2_WIDTH ||
            (height != RLV2_WINDOW_HEIGHT && height != RLV2_FULL_HEIGHT))
            return 0;
    } else if (width != RLV1_WIDTH || height != RLV1_HEIGHT) {
        return 0;
    }
    expected_frame_bytes = width * height / (color ? 1u : 8u);
    if (read16(file + 10u) != (color ? 8u : 1u) ||
        read32(file + 20u) != expected_frame_bytes ||
        read32(file + 24u) != 1u ||
        read32(file + 28u) != RLV_HEADER_SIZE)
        return 0;

    count = read32(file + 12u);
    table_offset = read32(file + 16u);
    video_fps = read16(file + 8u);
    if (count == 0u || video_fps == 0u || video_fps > 30u ||
        table_offset != RLV_HEADER_SIZE || count > (size - 32u) / 8u)
        return 0;

    for (index = 0u; index < count; index++) {
        const volatile unsigned char *entry = file + 32u + index * 8u;
        unsigned int offset = read32(entry);
        unsigned int frame_size = read32(entry + 4u);

        if (frame_size == 0u || offset < 32u + count * 8u ||
            offset > size || frame_size > size - offset ||
            (previous_end != 0u && offset != previous_end))
            return 0;
        previous_end = offset + frame_size;
    }

    video_file = file;
    video_file_size = size;
    video_width = width;
    video_height = height;
    video_frame_bytes = expected_frame_bytes;
    video_y = color && height == RLV2_FULL_HEIGHT ? 0u : VIDEO_Y;
    frame_count = count;
    video_color = color;
    frame_period_ms = (1000u + video_fps - 1u) / video_fps;
    return previous_end <= size;
}

static int parse_any(const volatile unsigned char *file, unsigned int size,
                     const volatile unsigned char **linked_audio,
                     unsigned int *linked_audio_size)
{
    unsigned int video_offset;
    unsigned int video_size;
    unsigned int audio_offset;
    unsigned int audio_size;

    *linked_audio = (const volatile unsigned char *)0;
    *linked_audio_size = 0u;
    if (size < AV_HEADER_SIZE ||
        !fourcc(file, 'A', 'V', '1', '2'))
        return parse_rlv(file, size);

    video_offset = read32(file + 8u);
    video_size = read32(file + 12u);
    audio_offset = read32(file + 16u);
    audio_size = read32(file + 20u);
    if (read16(file + 4u) != 1u || read16(file + 6u) != AV_HEADER_SIZE ||
        video_offset != AV_HEADER_SIZE || video_size > size - video_offset ||
        audio_offset != video_offset + video_size ||
        audio_size != size - audio_offset || audio_size == 0u)
        return 0;
    if (!parse_rlv(file + video_offset, video_size))
        return 0;
    *linked_audio = file + audio_offset;
    *linked_audio_size = audio_size;
    return 1;
}

static int decode_frame(unsigned int index)
{
    const volatile unsigned char *entry;
    const volatile unsigned char *input;
    unsigned int input_size;
    unsigned int input_position = 0u;
    unsigned int output_position = 0u;

    if (!video_valid || index >= frame_count)
        return 0;
    entry = video_file + 32u + index * 8u;
    input = video_file + read32(entry);
    input_size = read32(entry + 4u);

    while (input_position < input_size) {
        unsigned int control = input[input_position++];
        unsigned int count;
        unsigned int copy;

        if (control <= 127u) {
            count = control + 1u;
            if (count > input_size - input_position ||
                count > RLV1_FRAME_BYTES - output_position)
                return 0;
            for (copy = 0u; copy < count; copy++)
                decoded_frame[output_position + copy] = input[input_position + copy];
            input_position += count;
        } else {
            unsigned int value;
            count = 257u - control;
            if (input_position >= input_size ||
                count > RLV1_FRAME_BYTES - output_position)
                return 0;
            value = input[input_position++];
            for (copy = 0u; copy < count; copy++)
                decoded_frame[output_position + copy] = (unsigned char)value;
        }
        output_position += count;
    }
    return output_position == RLV1_FRAME_BYTES;
}

static int start_color_frame(unsigned int index)
{
    const volatile unsigned char *entry;
    const volatile unsigned char *input;
    unsigned int front_offset;
    unsigned int back_offset;
    unsigned int destination;

    if (!video_valid || !video_color || index >= frame_count)
        return 0;
    entry = video_file + 32u + index * 8u;
    input = video_file + read32(entry);
    graphics_get_buffer_pair(&front_offset, &back_offset);
    (void)front_offset;
    destination = back_offset + video_y * video_width;
    return dma_start(DMA_MODE_RLE,
                     dma_cpu_address_to_offset((unsigned int)input),
                     destination, read32(entry + 4u), video_frame_bytes, 0u) ==
           DMA_OK;
}

static int finish_color_frame(void)
{
    int status = dma_wait(1000u);
    dma_pending = 0;
    return status == DMA_OK;
}

static void reset_frame_schedule(void)
{
    unsigned int now = timer_read_ms();
    last_frame_ms = now;
    next_frame_ms = now + 1000u / video_fps;
    frame_time_accumulator = 1000u % video_fps;
}

static int select_video(const volatile unsigned char *file, unsigned int size,
                        int index, int temporary, const char *name)
{
    const volatile unsigned char *linked_audio;
    unsigned int linked_audio_size;

    if (!parse_any(file, size, &linked_audio, &linked_audio_size))
        return VIDEO_LOAD_FORMAT;
    if (audio_active && music_wav_memory_active(audio_file))
        music_set_playing(0);
    audio_active = 0;
    audio_file = linked_audio;
    audio_file_size = linked_audio_size;
    current_index = index;
    current_is_temp = temporary;
    copy_name(name);
    video_valid = 1;
    frame_index = 0u;
    dropped_frames = 0u;
    reset_frame_schedule();
    video_playing = 1;
    return VIDEO_LOAD_OK;
}

static int audio_owns_player(void)
{
    return audio_active && music_wav_memory_active(audio_file);
}

static void audio_pause(void)
{
    /* Music may have selected another source while Video was in the
       background. Never pause a source owned by a different application. */
    if (audio_owns_player())
        music_set_playing(0);
}

static void audio_play(int restart)
{
    if (audio_file == (const volatile unsigned char *)0) {
        audio_active = 0;
        return;
    }
    if (!audio_owns_player()) {
        /* Reattach the linked AV12 track after Music selected WAV, MP3 or the
           built-in demo. Keeping only a Boolean here caused WAV cross-talk. */
        if (music_use_wav_memory(audio_file, audio_file_size, 0,
                                 current_name) != MUSIC_LOAD_OK) {
            audio_active = 0;
            return;
        }
        audio_active = 1;
    }
    if (restart)
        music_restart();
    music_set_playing(1);
}

static int draw_current_frame(void)
{
    if (!video_valid)
        return 0;
    if (video_color) {
        if (!start_color_frame(frame_index))
            return 0;
        dma_pending = 1;
        return finish_color_frame();
    }
    if (!decode_frame(frame_index))
        return 0;
    graphics_draw_mono_x3(RLV1_X, RLV1_Y, RLV1_WIDTH, RLV1_HEIGHT,
                          decoded_frame, COLOR_WHITE, COLOR_BLACK);
    return 1;
}

static void draw_time(int x, int y, unsigned int seconds,
                      unsigned char color)
{
    unsigned int minutes = seconds / 60u;
    seconds %= 60u;
    if (minutes > 99u)
        minutes = 99u;
    graphics_draw_char(x, y, (unsigned char)('0' + minutes / 10u), color, -1);
    graphics_draw_char(x + 9, y, (unsigned char)('0' + minutes % 10u), color, -1);
    graphics_draw_char(x + 18, y, ':', color, -1);
    graphics_draw_char(x + 27, y, (unsigned char)('0' + seconds / 10u), color, -1);
    graphics_draw_char(x + 36, y, (unsigned char)('0' + seconds % 10u), color, -1);
}

static void draw_dynamic(void)
{
    unsigned int filled = 0u;

    graphics_rect(48, 656, 928, 10, UI_COLOR_PANEL);
    if (frame_count != 0u) {
        if (frame_count <= 928u)
            filled = (frame_index + 1u) * 928u / frame_count;
        else
            filled = (frame_index + 1u) / (frame_count / 928u + 1u);
        if (filled > 928u)
            filled = 928u;
    }
    if (filled != 0u)
        graphics_rect(48, 656, (int)filled, 10, UI_COLOR_RED);

    graphics_rect(32, 676, 960, 28, UI_COLOR_BG);
    graphics_draw_text(48, 682,
                       video_playing ? "PLAYING" : "PAUSED / STOPPED",
                       video_playing ? UI_COLOR_GREEN : UI_COLOR_MUTED, -1);
    if (video_valid) {
        draw_time(280, 682, frame_index / video_fps, UI_COLOR_TEXT);
        graphics_draw_text(328, 682, "/", UI_COLOR_BORDER, -1);
        draw_time(346, 682, frame_count / video_fps, UI_COLOR_MUTED);
    }
    graphics_draw_text(520, 682, "Clip:", UI_COLOR_MUTED, -1);
    graphics_draw_char(574, 682,
                       (unsigned char)('0' + (current_is_temp ?
                                              media_count(MEDIA_TYPE_RLV) + 1u :
                                              (current_index < 0 ? 0u :
                                               (unsigned int)current_index + 1u))),
                       UI_COLOR_ACCENT, -1);
    graphics_draw_text(680, 682, "Loop:", UI_COLOR_MUTED, -1);
    graphics_draw_text(734, 682, loop_enabled ? "On" : "Off",
                       loop_enabled ? UI_COLOR_GREEN : UI_COLOR_YELLOW, -1);
    graphics_draw_text(820, 682, audio_file != (const volatile unsigned char *)0 ?
                                 "AV" : "--",
                       audio_file != (const volatile unsigned char *)0 ?
                                 UI_COLOR_GREEN : UI_COLOR_MUTED, -1);
    graphics_draw_text(900, 682, video_color ? "DMA" : "CPU",
                       video_color ? UI_COLOR_GREEN : UI_COLOR_YELLOW, -1);
}

int video_play_index(unsigned int index)
{
    media_item item;
    if (dma_pending)
        finish_color_frame();
    if (media_stat(MEDIA_TYPE_RLV, index, &item) != MEDIA_OK)
        return VIDEO_LOAD_FORMAT;
    return select_video((const volatile unsigned char *)item.address, item.size,
                        (int)index, 0, item.name);
}

int video_play_temp(void)
{
    if (dma_pending)
        finish_color_frame();
    if (!temp_valid)
        return VIDEO_LOAD_FORMAT;
    return select_video((const volatile unsigned char *)VIDEO_TEMP_ADDRESS,
                        temp_size, (int)media_count(MEDIA_TYPE_RLV), 1,
                        temp_name);
}

int video_next(int direction)
{
    unsigned int persistent_count = media_count(MEDIA_TYPE_RLV);
    int total = (int)persistent_count + (temp_valid ? 1 : 0);
    int current;
    int next;
    if (total == 0)
        return VIDEO_LOAD_FORMAT;
    current = current_is_temp ? (int)persistent_count : current_index;
    if (current < 0 || current >= total)
        next = direction < 0 ? total - 1 : 0;
    else
        next = (current + (direction < 0 ? -1 : 1) + total) % total;
    return next < (int)persistent_count ? video_play_index((unsigned int)next) :
                                          video_play_temp();
}

int video_remove_index(unsigned int index)
{
    media_item item;
    int removed_current;

    if (media_stat(MEDIA_TYPE_RLV, index, &item) != MEDIA_OK)
        return VIDEO_LOAD_FORMAT;
    removed_current = !current_is_temp && current_index == (int)index;
    if (removed_current) {
        audio_pause();
        audio_active = 0;
        audio_file = (const volatile unsigned char *)0;
        audio_file_size = 0u;
        video_playing = 0;
        video_valid = 0;
        current_index = -1;
        copy_name("No video selected");
    } else if (!current_is_temp && current_index > (int)index) {
        current_index--;
    }

    if (media_remove(MEDIA_TYPE_RLV, index) != MEDIA_OK)
        return VIDEO_LOAD_FORMAT;
    if (removed_current && media_count(MEDIA_TYPE_RLV) != 0u) {
        video_play_index(0u);
        video_playing = 0;
    }
    return VIDEO_LOAD_OK;
}

int video_remove_temp(void)
{
    if (!temp_valid)
        return VIDEO_LOAD_FORMAT;
    temp_valid = 0;
    temp_size = 0u;
    temp_name[0] = '\0';
    if (current_is_temp) {
        audio_pause();
        audio_active = 0;
        audio_file = (const volatile unsigned char *)0;
        audio_file_size = 0u;
        video_playing = 0;
        video_valid = 0;
        current_is_temp = 0;
        current_index = -1;
        copy_name("No video selected");
    }
    return VIDEO_LOAD_OK;
}

int video_temp_stat(const char **name, unsigned int *size)
{
    if (!temp_valid || name == 0 || size == 0)
        return VIDEO_LOAD_FORMAT;
    *name = temp_name;
    *size = temp_size;
    return VIDEO_LOAD_OK;
}

unsigned int video_temp_free(void)
{
    return temp_valid && temp_size <= VIDEO_TEMP_CAPACITY ?
           VIDEO_TEMP_CAPACITY - temp_size : VIDEO_TEMP_CAPACITY;
}

void video_print_load_diagnosis(void)
{
    if (last_load_file == 0 || last_load_size < RLV_HEADER_SIZE + 8u) {
        putstr("RLV diagnostic: no completed upload\n");
        return;
    }
    putstr("RLV diagnostic: address=");
    putuint((unsigned int)last_load_file);
    putstr(", size=");
    putuint(last_load_size);
    putstr(", magic=");
    putch((char)last_load_file[0]);
    putch((char)last_load_file[1]);
    putch((char)last_load_file[2]);
    putch((char)last_load_file[3]);
    putstr("\n  width=");
    putuint(read16(last_load_file + 4u));
    putstr(", height=");
    putuint(read16(last_load_file + 6u));
    putstr(", fps=");
    putuint(read16(last_load_file + 8u));
    putstr(", bpp=");
    putuint(read16(last_load_file + 10u));
    putstr("\n  frames=");
    putuint(read32(last_load_file + 12u));
    putstr(", table=");
    putuint(read32(last_load_file + 16u));
    putstr(", frame bytes=");
    putuint(read32(last_load_file + 20u));
    putstr(", flags=");
    putuint(read32(last_load_file + 24u));
    putstr(", data offset=");
    putuint(read32(last_load_file + 28u));
    putstr("\n  first frame offset=");
    putuint(read32(last_load_file + 32u));
    putstr(", compressed bytes=");
    putuint(read32(last_load_file + 36u));
    putch('\n');
}

int video_uart_load(unsigned int size, const char *name)
{
    volatile unsigned char *destination;
    unsigned int address = 0u;
    unsigned int slot = 0u;
    unsigned int index;
    unsigned int received = 0u;
    unsigned int start_ms;
    unsigned int last_byte_ms;
    int temporary = size > MEDIA_SLOT_CAPACITY;
    int status = VIDEO_LOAD_OK;

    if (size < RLV_HEADER_SIZE + 8u || size > VIDEO_TEMP_CAPACITY)
        return VIDEO_LOAD_BAD_SIZE;
    if ((DDR_STATUS & 1u) == 0u)
        return VIDEO_LOAD_DDR;
    if (name == 0)
        name = "video.rlv";
    if (temporary) {
        destination = (volatile unsigned char *)VIDEO_TEMP_ADDRESS;
        temp_valid = 0;
        temp_size = 0u;
        if (current_is_temp) {
            video_valid = 0;
            current_is_temp = 0;
            current_index = -1;
            copy_name("No video selected");
        }
    } else {
        if (media_create(MEDIA_TYPE_RLV, name, size,
                         &address, &slot) != MEDIA_OK)
            return VIDEO_LOAD_FULL;
        destination = (volatile unsigned char *)address;
    }

    video_playing = 0;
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
            status = VIDEO_LOAD_TIMEOUT;
            break;
        }
        if (uart_stream_overflowed()) {
            status = VIDEO_LOAD_OVERFLOW;
            break;
        }
    }
    uart_stream_end();
    if (status != VIDEO_LOAD_OK) {
        if (!temporary)
            media_abort(MEDIA_TYPE_RLV, slot);
        return status;
    }

    index = media_count(MEDIA_TYPE_RLV);
    if (temporary) {
        temp_valid = 1;
        temp_size = size;
        copy_string(temp_name, name);
    } else {
        for (index = 0u; index < media_count(MEDIA_TYPE_RLV); index++) {
            media_item item;
            if (media_stat(MEDIA_TYPE_RLV, index, &item) == MEDIA_OK &&
                item.slot == slot)
                break;
        }
    }
    last_load_file = destination;
    last_load_size = size;
    status = select_video(destination, size, (int)index, temporary, name);
    if (status != VIDEO_LOAD_OK) {
        if (temporary)
            temp_valid = 0;
        else
            media_abort(MEDIA_TYPE_RLV, slot);
        return status;
    }
    video_playing = 0;
    return VIDEO_LOAD_OK;
}

int video_save_flash(void)
{
    return media_save(MEDIA_TYPE_RLV);
}

int video_restore_flash(void)
{
    int status = media_restore(MEDIA_TYPE_RLV);
    unsigned int index = 0u;

    audio_pause();
    audio_active = 0;
    audio_file = (const volatile unsigned char *)0;
    audio_file_size = 0u;
    current_index = -1;
    current_is_temp = 0;
    video_valid = 0;
    video_playing = 0;
    if (status != FLASH_BLOB_OK)
        return status;
    while (index < media_count(MEDIA_TYPE_RLV)) {
        media_item item;
        if (media_stat(MEDIA_TYPE_RLV, index, &item) != MEDIA_OK ||
            !parse_rlv((const volatile unsigned char *)item.address, item.size)) {
            media_remove(MEDIA_TYPE_RLV, index);
            continue;
        }
        index++;
    }
    if (media_count(MEDIA_TYPE_RLV) != 0u) {
        video_play_index(0u);
        video_playing = 0;
    }
    return status;
}

static void draw_interface(void)
{
    graphics_rect(0, 0, GFX_WIDTH, 52, UI_COLOR_PANEL);
    graphics_rect(0, 50, GFX_WIDTH, 2, UI_COLOR_RED);
    graphics_rect(20, 14, 4, 24, UI_COLOR_RED);
    graphics_draw_text(36, 16, "VIDEO", UI_COLOR_TEXT, -1);
    graphics_draw_text(192, 16, current_name, UI_COLOR_MUTED, -1);
    if (!video_valid) {
        ui_draw_panel(192, 212, 640, 216, UI_COLOR_RED);
        graphics_draw_text(344, 270, "No RLV video loaded", UI_COLOR_TEXT, -1);
        graphics_draw_text(328, 330, "Upload an RLV / AV12 clip from Terminal",
                           UI_COLOR_MUTED, -1);
    }
    draw_dynamic();
    ui_draw_footer("Enter: pause   R: restart   L: loop   N/P: clip   Esc", 0);
}

void video_open(void)
{
    video_playing = video_valid;
    if (video_playing)
        audio_play(0);
    graphics_fill(UI_COLOR_BG);
    if (video_valid) {
        if (video_color) {
            if (video_height != RLV2_FULL_HEIGHT)
                graphics_rect(0, VIDEO_Y, GFX_WIDTH, RLV2_WINDOW_HEIGHT,
                              COLOR_BLACK);
            /* Never block the keyboard path on the first DMA frame.  The
               interface remains visible until video_tick completes it. */
        } else {
            graphics_rect(RLV1_X, RLV1_Y, RLV1_WIDTH * 3, RLV1_HEIGHT * 3,
                          COLOR_BLACK);
            if (!draw_current_frame())
                video_playing = 0;
        }
    }
    draw_interface();
    graphics_present_full();
    if (video_valid)
        reset_frame_schedule();
    graphics_set_mode(DISPLAY_MODE_GRAPHICS);
}

void video_close(void)
{
    video_playing = 0;
    audio_pause();
    /* A pending DMA frame owns only the application back buffer.  It is
       completed before another application is allowed to reuse that pair. */
}

void video_release_graphics(void)
{
    if (dma_pending) {
        if (finish_color_frame() == 0)
            video_playing = 0;
    }
}

void video_shutdown(void)
{
    video_playing = 0;
    audio_pause();
    video_release_graphics();
}

void video_tick(void)
{
    unsigned int now;
    unsigned int advance;

    /* A DMA frame already owns the back buffer. Complete and present it even
       if playback was paused after the transfer began. */
    if (dma_pending) {
        if ((dma_status() & DMA_STATUS_BUSY) != 0u)
            return;
        if (!finish_color_frame()) {
            video_playing = 0;
            audio_pause();
            draw_interface();
            graphics_present_no_sync();
            return;
        }
        /* Full-height frames cover the entire DDR buffer, so restore the
           controls after every transfer instead of hiding the application UI. */
        if (video_height == RLV2_FULL_HEIGHT)
            draw_interface();
        else
            draw_dynamic();
        graphics_present_no_sync();
        return;
    }
    if (!video_valid || !video_playing)
        return;
    now = timer_read_ms();

    if (video_color) {
        unsigned int next = frame_index;
        int wrapped = 0;

        if ((int)(now - next_frame_ms) < 0)
            return;
        for (;;) {
            if (next + 1u >= frame_count) {
                if (!loop_enabled) {
                    frame_index = frame_count - 1u;
                    video_playing = 0;
                    audio_pause();
                    break;
                }
                next = 0u;
                wrapped = 1;
            } else {
                next++;
            }
            frame_time_accumulator += 1000u;
            next_frame_ms += frame_time_accumulator / video_fps;
            frame_time_accumulator %= video_fps;
            frame_index = next;
            if ((int)(now - next_frame_ms) < 0)
                break;
            /* The deadline for this candidate has already passed: drop it. */
            dropped_frames++;
        }
        if (video_playing) {
            /* A one-frame clip is a static image with an independent audio
               track.  Do not restart that track every 1/fps seconds. */
            if (wrapped && frame_count > 1u)
                audio_play(1);
            if (start_color_frame(frame_index)) {
                dma_pending = 1;
            } else {
                video_playing = 0;
                audio_pause();
                draw_interface();
                graphics_present_no_sync();
            }
        }
        return;
    }

    advance = (now - last_frame_ms) / frame_period_ms;
    if (advance == 0u)
        return;

    last_frame_ms += advance * frame_period_ms;
    if (loop_enabled) {
        advance %= frame_count;
        frame_index += advance;
        if (frame_index >= frame_count)
            frame_index -= frame_count;
    } else if (advance >= frame_count - 1u - frame_index) {
        frame_index = frame_count - 1u;
        video_playing = 0;
    } else {
        frame_index += advance;
    }
    if (!draw_current_frame())
        video_playing = 0;
    draw_dynamic();
    graphics_present_no_sync();
}

int video_input_ready(void)
{
    return !dma_pending || (dma_status() & DMA_STATUS_BUSY) == 0u;
}

void video_handle_key(unsigned int key_type, unsigned int key_ascii)
{
    int changed_clip = 0;
    if (dma_pending) {
        if ((dma_status() & DMA_STATUS_BUSY) != 0u)
            return;
        if (!finish_color_frame()) {
            video_playing = 0;
            audio_pause();
        }
    }
    if (key_type == KEY_TYPE_ENTER && video_valid) {
        video_playing = !video_playing;
        if (video_playing)
            audio_play(0);
        else
            audio_pause();
        reset_frame_schedule();
    } else if (key_type == KEY_TYPE_CHAR && video_valid &&
               (key_ascii == (unsigned int)'r' ||
                key_ascii == (unsigned int)'R')) {
        frame_index = 0u;
        reset_frame_schedule();
        video_playing = 1;
        audio_play(1);
    } else if (key_type == KEY_TYPE_CHAR &&
               (key_ascii == (unsigned int)'l' ||
                key_ascii == (unsigned int)'L')) {
        loop_enabled = !loop_enabled;
    } else if (key_type == KEY_TYPE_LEFT || key_type == KEY_TYPE_UP ||
               (key_type == KEY_TYPE_CHAR &&
                (key_ascii == (unsigned int)'p' ||
                 key_ascii == (unsigned int)'P'))) {
        changed_clip = video_next(-1) == VIDEO_LOAD_OK;
    } else if (key_type == KEY_TYPE_RIGHT || key_type == KEY_TYPE_DOWN ||
               (key_type == KEY_TYPE_CHAR &&
                (key_ascii == (unsigned int)'n' ||
                 key_ascii == (unsigned int)'N'))) {
        changed_clip = video_next(1) == VIDEO_LOAD_OK;
    } else {
        return;
    }

    if (changed_clip) {
        video_open();
        return;
    }
    if (video_valid && !draw_current_frame()) {
        video_playing = 0;
        audio_pause();
    }
    if (video_valid && video_color && video_height == RLV2_FULL_HEIGHT)
        draw_interface();
    else
        draw_dynamic();
    graphics_present_no_sync();
}
