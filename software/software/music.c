#include "music.h"
#include "sys.h"
#include "graphics.h"
#include "ui_theme.h"
#include "keyboard.h"
#include "timer.h"
#include "uart_stream.h"
#include "flash_blob.h"
#include "media.h"
#include "mp3.h"

#define MUSIC_CONTROL (*(volatile unsigned int *)0x00600000u)
#define MUSIC_RATE    (*(volatile unsigned int *)0x00600004u)
#define MUSIC_SAMPLE  (*(volatile unsigned int *)0x00600008u)
#define MUSIC_STATUS  (*(volatile unsigned int *)0x00600000u)
#define DDR_STATUS    (*(volatile unsigned int *)0x00500000u)

#define MUSIC_CLOCK_HZ     50000000u
#define DEMO_SAMPLE_RATE   8000u
#define DEMO_FRAME_COUNT   32000u
#define UI_REFRESH_MS      500u
#define AUDIO_REFILL_BURST 128u
#define AUDIO_FIFO_DEPTH   2048u
#define VOLUME_MAX         8u

struct wav_description {
    const volatile unsigned char *data;
    unsigned int data_size;
    unsigned int sample_rate;
    unsigned int bits_per_sample;
    unsigned int frame_count;
};

static struct wav_description current_song;
static unsigned int sample_position;
static unsigned int last_ui_ms;
static unsigned int demo_last_ms;
static int source_external;
static int source_mp3;
static const volatile unsigned char *source_file;
static int playback_requested;
static int external_end_pending;
static int current_wav_index = -1;
static int loop_enabled = 1;
static int ui_active;
static unsigned int volume = VOLUME_MAX;
static char current_name[MEDIA_NAME_MAX] = "Built-in Chiptune";
static unsigned int debug_stage;
static unsigned int debug_position;
static unsigned int debug_chunk_id;
static unsigned int debug_chunk_size;
static unsigned int debug_format;
static unsigned int debug_channels;
static unsigned int debug_rate;
static unsigned int debug_bits;
static unsigned int debug_data_size;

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

static void copy_name(const char *name)
{
    unsigned int index = 0u;
    if (name == 0)
        name = "Unnamed";
    while (index + 1u < MEDIA_NAME_MAX && name[index] != '\0') {
        current_name[index] = name[index];
        index++;
    }
    current_name[index] = '\0';
}

static int parse_wav(const volatile unsigned char *file, unsigned int size,
                     struct wav_description *result)
{
    unsigned int position = 12u;
    unsigned int format = 0u;
    unsigned int channels = 0u;
    unsigned int sample_rate = 0u;
    unsigned int bits = 0u;
    const volatile unsigned char *pcm_data = (const volatile unsigned char *)0;
    unsigned int pcm_size = 0u;

    debug_stage = 1u;
    debug_position = 12u;
    debug_chunk_id = 0u;
    debug_chunk_size = 0u;
    debug_format = 0u;
    debug_channels = 0u;
    debug_rate = 0u;
    debug_bits = 0u;
    debug_data_size = 0u;

    if (size < 12u || !fourcc(file, 'R', 'I', 'F', 'F') ||
        !fourcc(file + 8, 'W', 'A', 'V', 'E'))
        return 0;

    debug_stage = 2u;
    while (position + 8u <= size) {
        unsigned int chunk_size = read32(file + position + 4u);
        unsigned int chunk_data = position + 8u;

        debug_position = position;
        debug_chunk_id = read32(file + position);
        debug_chunk_size = chunk_size;
        if (chunk_size > size - chunk_data)
            return 0;

        if (fourcc(file + position, 'f', 'm', 't', ' ') && chunk_size >= 16u) {
            format = read16(file + chunk_data);
            channels = read16(file + chunk_data + 2u);
            sample_rate = read32(file + chunk_data + 4u);
            bits = read16(file + chunk_data + 14u);
        } else if (fourcc(file + position, 'd', 'a', 't', 'a')) {
            pcm_data = file + chunk_data;
            pcm_size = chunk_size;
        }
        position = chunk_data + chunk_size + (chunk_size & 1u);
    }

    debug_format = format;
    debug_channels = channels;
    debug_rate = sample_rate;
    debug_bits = bits;
    debug_data_size = pcm_size;
    debug_stage = 3u;
    if (format != 1u || channels != 1u ||
        (bits != 8u && bits != 16u) ||
        sample_rate < 4000u || sample_rate > 48000u ||
        pcm_data == (const volatile unsigned char *)0 || pcm_size == 0u)
        return 0;

    debug_stage = 0u;
    result->data = pcm_data;
    result->data_size = pcm_size;
    result->sample_rate = sample_rate;
    result->bits_per_sample = bits;
    result->frame_count = pcm_size / (bits / 8u);
    return result->frame_count != 0u;
}

void music_wav_diagnose(void)
{
    unsigned int index;
    putstr("WAV diagnostic: stage=");
    putuint(debug_stage);
    putstr(" chunk_offset=");
    putuint(debug_position);
    putstr(" chunk_size=");
    putuint(debug_chunk_size);
    putstr("\nLast chunk: ");
    for (index = 0u; index < 4u; index++) {
        unsigned char ch = (unsigned char)(debug_chunk_id >> (index * 8u));
        putch(ch >= 32u && ch <= 126u ? (char)ch : '.');
    }
    putstr("\nfmt=");
    putuint(debug_format);
    putstr(" channels=");
    putuint(debug_channels);
    putstr(" rate=");
    putuint(debug_rate);
    putstr(" bits=");
    putuint(debug_bits);
    putstr(" data=");
    putuint(debug_data_size);
    putch('\n');
}

int music_is_playing(void)
{
    return (MUSIC_STATUS & 1u) != 0u;
}

void music_set_playing(int playing)
{
    playback_requested = playing != 0;
    MUSIC_CONTROL = (playing ? 1u : 0u) |
                    (source_external ? 4u : 0u);
}

void music_restart(void)
{
    sample_position = 0u;
    playback_requested = 1;
    external_end_pending = 0;
    demo_last_ms = timer_read_ms();
    /* Restart and playback share one hardware command.  The main audio service
       refills the flushed FIFO, keeping software and hardware positions in
       the same state as the previously board-proven playback path. */
    MUSIC_CONTROL = 3u | (source_external ? 4u : 0u);
}

static void select_demo(void)
{
    mp3_cancel_decode();
    MUSIC_CONTROL = 0u;
    source_external = 0;
    source_mp3 = 0;
    source_file = (const volatile unsigned char *)0;
    playback_requested = 0;
    external_end_pending = 0;
    current_wav_index = -1;
    sample_position = 0u;
    demo_last_ms = timer_read_ms();
    copy_name("Built-in Chiptune");
    MUSIC_RATE = MUSIC_CLOCK_HZ / DEMO_SAMPLE_RATE - 1u;
    MUSIC_CONTROL = 2u;
}

static void select_external(const struct wav_description *description,
                            int mp3_source, const char *name)
{
    MUSIC_CONTROL = 0u;
    current_song = *description;
    source_external = 1;
    source_mp3 = mp3_source;
    source_file = (const volatile unsigned char *)0;
    playback_requested = 0;
    external_end_pending = 0;
    sample_position = 0u;
    copy_name(name);
    MUSIC_RATE = MUSIC_CLOCK_HZ / current_song.sample_rate - 1u;
    MUSIC_CONTROL = 6u;
}

void music_init(void)
{
    /* The UART loader resets the CPU, but music_player is reset only by the
       board reset.  Establish a known hardware state before any QSPI restore
       or background service can observe the previous program's FIFO state. */
    ui_active = 0;
    select_demo();
}

static int select_wav(unsigned int index, int playing)
{
    media_item item;
    struct wav_description description;

    mp3_cancel_decode();
    if (media_stat(MEDIA_TYPE_WAV, index, &item) != MEDIA_OK ||
        !parse_wav((const volatile unsigned char *)item.address,
                   item.size, &description))
        return MUSIC_LOAD_FORMAT;
    current_wav_index = (int)index;
    select_external(&description, 0, item.name);
    source_file = (const volatile unsigned char *)item.address;
    music_set_playing(playing);
    return MUSIC_LOAD_OK;
}

void music_use_mp3_pcm(const mp3_pcm_description *description)
{
    struct wav_description external;

    if (description == 0 || description->frame_count == 0u ||
        description->sample_rate < 4000u || description->sample_rate > 48000u)
        return;
    external.data = description->data;
    external.data_size = description->frame_count * 2u;
    external.sample_rate = description->sample_rate;
    external.bits_per_sample = 16u;
    external.frame_count = description->frame_count;
    current_wav_index = -1;
    select_external(&external, 1, description->name);
}

int music_use_wav_memory(const volatile unsigned char *file, unsigned int size,
                         int playing, const char *name)
{
    struct wav_description description;

    mp3_cancel_decode();
    if (!parse_wav(file, size, &description))
        return MUSIC_LOAD_FORMAT;
    current_wav_index = -1;
    select_external(&description, 0, name);
    source_file = file;
    music_set_playing(playing);
    return MUSIC_LOAD_OK;
}

int music_wav_memory_active(const volatile unsigned char *file)
{
    return file != (const volatile unsigned char *)0 && source_external &&
           !source_mp3 && source_file == file;
}

int music_play_media(unsigned int type, unsigned int index)
{
    if (type == MEDIA_TYPE_WAV)
        return select_wav(index, 1);
    if (type == MEDIA_TYPE_MP3)
        return mp3_play_index(index);
    return MUSIC_LOAD_FORMAT;
}

int music_next(int direction)
{
    unsigned int wav_count = media_count(MEDIA_TYPE_WAV);
    unsigned int count = wav_count + media_count(MEDIA_TYPE_MP3);
    int current;
    int next;

    if (count == 0u)
        return MUSIC_LOAD_FORMAT;
    if (mp3_is_decoding())
        current = (int)wav_count + mp3_current_index();
    else if (source_mp3)
        current = (int)wav_count + mp3_current_index();
    else
        current = current_wav_index;

    if (current < 0 || (unsigned int)current >= count)
        next = direction < 0 ? (int)count - 1 : 0;
    else
        next = ((int)current + (direction < 0 ? -1 : 1) + (int)count) %
               (int)count;

    if ((unsigned int)next < wav_count)
        return select_wav((unsigned int)next, 1);
    return mp3_play_index((unsigned int)next - wav_count);
}

int music_remove_media(unsigned int type, unsigned int index)
{
    media_item item;
    int mp3_index;

    if (media_stat(type, index, &item) != MEDIA_OK)
        return MUSIC_LOAD_FORMAT;
    if (type == MEDIA_TYPE_WAV) {
        if (current_wav_index == (int)index)
            select_demo();
        else if (current_wav_index > (int)index)
            current_wav_index--;
    } else if (type == MEDIA_TYPE_MP3) {
        mp3_index = mp3_current_index();
        if (mp3_index == (int)index)
            select_demo();
        mp3_note_removed(index);
    } else {
        return MUSIC_LOAD_FORMAT;
    }
    return media_remove(type, index) == MEDIA_OK ? MUSIC_LOAD_OK :
                                                   MUSIC_LOAD_FORMAT;
}

int music_uart_load(unsigned int size, const char *name)
{
    volatile unsigned char *destination;
    struct wav_description description;
    media_item item;
    unsigned int address;
    unsigned int slot;
    unsigned int index;
    unsigned int received = 0u;
    unsigned int start_ms;
    unsigned int last_byte_ms;
    int status = MUSIC_LOAD_OK;
    int create_status;

    if (size < 12u || size > MEDIA_SLOT_CAPACITY)
        return MUSIC_LOAD_BAD_SIZE;
    if ((DDR_STATUS & 1u) == 0u)
        return MUSIC_LOAD_DDR;
    if (name == 0)
        name = "music.wav";

    create_status = media_create(MEDIA_TYPE_WAV, name, size, &address, &slot);
    if (create_status != MEDIA_OK)
        return MUSIC_LOAD_FULL;
    destination = (volatile unsigned char *)address;

    music_set_playing(0);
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
            status = MUSIC_LOAD_TIMEOUT;
            break;
        }
        if (uart_stream_overflowed()) {
            status = MUSIC_LOAD_OVERFLOW;
            break;
        }
    }
    uart_stream_end();
    if (status != MUSIC_LOAD_OK) {
        media_abort(MEDIA_TYPE_WAV, slot);
        return status;
    }
    if (!parse_wav(destination, size, &description)) {
        media_abort(MEDIA_TYPE_WAV, slot);
        return MUSIC_LOAD_FORMAT;
    }

    for (index = 0u; index < media_count(MEDIA_TYPE_WAV); index++) {
        if (media_stat(MEDIA_TYPE_WAV, index, &item) == MEDIA_OK &&
            item.slot == slot) {
            select_wav(index, 0);
            break;
        }
    }
    return MUSIC_LOAD_OK;
}

int music_save_flash(void)
{
    return media_save(MEDIA_TYPE_WAV);
}

int music_restore_flash(void)
{
    int status = media_restore(MEDIA_TYPE_WAV);
    unsigned int index = 0u;

    if (status != FLASH_BLOB_OK)
        return status;
    while (index < media_count(MEDIA_TYPE_WAV)) {
        media_item item;
        struct wav_description description;
        if (media_stat(MEDIA_TYPE_WAV, index, &item) != MEDIA_OK ||
            !parse_wav((const volatile unsigned char *)item.address,
                       item.size, &description)) {
            media_remove(MEDIA_TYPE_WAV, index);
            continue;
        }
        index++;
    }
    if (media_count(MEDIA_TYPE_WAV) != 0u)
        select_wav(0u, 0);
    return status;
}

static void draw_unsigned(int x, int y, unsigned int value,
                          unsigned char color)
{
    char digits[10];
    unsigned int count = 0u;

    if (value == 0u) {
        graphics_draw_char(x, y, '0', color, -1);
        return;
    }
    while (value != 0u) {
        digits[count] = (char)('0' + value % 10u);
        count++;
        value /= 10u;
    }
    while (count != 0u) {
        count--;
        graphics_draw_char(x, y, (unsigned char)digits[count], color, -1);
        x += 9;
    }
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

static unsigned int current_rate(void)
{
    return source_external ? current_song.sample_rate : DEMO_SAMPLE_RATE;
}

static unsigned int current_frames(void)
{
    return source_external ? current_song.frame_count : DEMO_FRAME_COUNT;
}

#define MUSIC_PROGRESS_WIDTH 840u

static void draw_dynamic(void)
{
    unsigned int rate = current_rate();
    unsigned int frames = current_frames();
    unsigned int filled = 0u;
    unsigned int tracks = media_count(MEDIA_TYPE_WAV) +
                          media_count(MEDIA_TYPE_MP3);
    int decoding = mp3_is_decoding();

    graphics_rect(224, 108, 704, 104, UI_COLOR_PANEL);
    graphics_draw_text(224, 118,
                       decoding ? mp3_selected_name() : current_name,
                       UI_COLOR_TEXT, -1);
    graphics_draw_text(224, 154,
                       decoding ? "DECODING..." :
                       (music_is_playing() ? "PLAYING" : "PAUSED / STOPPED"),
                       decoding ? UI_COLOR_YELLOW :
                       (music_is_playing() ? UI_COLOR_GREEN : UI_COLOR_MUTED), -1);
    draw_time(224, 188, sample_position / rate, UI_COLOR_TEXT);
    graphics_draw_text(272, 188, "/", UI_COLOR_BORDER, -1);
    draw_time(290, 188, frames / rate, UI_COLOR_MUTED);

    graphics_rect(88, 254, (int)MUSIC_PROGRESS_WIDTH, 12, UI_COLOR_BG);
    if (frames != 0u) {
        filled = sample_position / (frames / MUSIC_PROGRESS_WIDTH + 1u);
        if (filled > MUSIC_PROGRESS_WIDTH)
            filled = MUSIC_PROGRESS_WIDTH;
    }
    if (filled != 0u)
        graphics_rect(88, 254, (int)filled, 12, UI_COLOR_PURPLE);

    graphics_rect(72, 298, 880, 72, UI_COLOR_PANEL);
    graphics_draw_text(96, 312, "Tracks:", UI_COLOR_MUTED, -1);
    draw_unsigned(168, 312, tracks, UI_COLOR_ACCENT);
    graphics_draw_text(296, 312, "Rate:", UI_COLOR_MUTED, -1);
    draw_unsigned(360, 312, rate, UI_COLOR_ACCENT);
    graphics_draw_text(440, 312, "Hz", UI_COLOR_MUTED, -1);
    ui_draw_tag(808, 302,
                source_external ? (source_mp3 ? "MP3" : "WAV") : "DEMO",
                UI_COLOR_PURPLE);
    graphics_draw_text(96, 344, "Loop:", UI_COLOR_MUTED, -1);
    graphics_draw_text(160, 344, loop_enabled ? "On" : "Off",
                       loop_enabled ? UI_COLOR_GREEN : UI_COLOR_YELLOW, -1);
    graphics_draw_text(296, 344, "Volume:", UI_COLOR_MUTED, -1);
    if (source_external) {
        draw_unsigned(376, 344, volume * 125u / 10u, UI_COLOR_ACCENT);
        graphics_draw_text(420, 344, "%", UI_COLOR_ACCENT, -1);
    } else {
        graphics_draw_text(376, 344, "External only", UI_COLOR_BORDER, -1);
    }
}

static void draw_playback_dynamic(void)
{
    unsigned int rate = current_rate();
    unsigned int frames = current_frames();
    unsigned int filled = 0u;
    int decoding = mp3_is_decoding();

    graphics_rect(224, 146, 300, 24, UI_COLOR_PANEL);
    graphics_draw_text(224, 154,
                       decoding ? "DECODING..." :
                       (music_is_playing() ? "PLAYING" : "PAUSED / STOPPED"),
                       decoding ? UI_COLOR_YELLOW :
                       (music_is_playing() ? UI_COLOR_GREEN : UI_COLOR_MUTED), -1);
    graphics_rect(224, 180, 180, 24, UI_COLOR_PANEL);
    draw_time(224, 188, sample_position / rate, UI_COLOR_TEXT);
    graphics_draw_text(272, 188, "/", UI_COLOR_BORDER, -1);
    draw_time(290, 188, frames / rate, UI_COLOR_MUTED);

    graphics_rect(88, 254, (int)MUSIC_PROGRESS_WIDTH, 12, UI_COLOR_BG);
    if (frames != 0u) {
        filled = sample_position / (frames / MUSIC_PROGRESS_WIDTH + 1u);
        if (filled > MUSIC_PROGRESS_WIDTH)
            filled = MUSIC_PROGRESS_WIDTH;
    }
    if (filled != 0u)
        graphics_rect(88, 254, (int)filled, 12, UI_COLOR_PURPLE);
}

static void present_playback_dynamic(void)
{
    draw_playback_dynamic();
    graphics_present_no_sync();
    draw_playback_dynamic();
}

void music_open(void)
{
    ui_active = 1;
    last_ui_ms = timer_read_ms();
    ui_draw_header("MUSIC", "WAV / MP3 | PWM AUDIO", UI_COLOR_PURPLE);

    ui_draw_panel(48, 82, 928, 308, UI_COLOR_PURPLE);
    graphics_circle(132, 166, 54, UI_COLOR_PANEL_ALT);
    graphics_rect(132, 124, 10, 62, UI_COLOR_PURPLE);
    graphics_rect(132, 124, 48, 10, UI_COLOR_PURPLE);
    graphics_rect(170, 132, 10, 44, UI_COLOR_PURPLE);
    graphics_circle(122, 184, 15, UI_COLOR_PURPLE);
    graphics_circle(160, 174, 15, UI_COLOR_PURPLE);
    draw_dynamic();

    ui_draw_footer("Enter: pause   N/P: track   R: restart   L: loop   +/-: volume   D: demo   Esc",
                   0);
    graphics_present_full();
    graphics_set_mode(DISPLAY_MODE_GRAPHICS);
}

void music_close(void)
{
    ui_active = 0;
}

void music_shutdown(void)
{
    ui_active = 0;
    music_set_playing(0);
}

void music_audio_tick(void)
{
    unsigned int status = MUSIC_STATUS;

    /* Take one coherent hardware snapshot.  The software request records the
       most recent play/pause command; requiring the hardware playing bit here
       as well could leave a newly selected external source at frame zero.
       Refill still depends on the live FIFO request and stops on pause. */
    if (source_external && playback_requested && !mp3_is_decoding() &&
        (status & 2u) != 0u) {
        unsigned int remaining = status >> 16;
        unsigned int burst = remaining > AUDIO_REFILL_BURST ?
                             AUDIO_REFILL_BURST : remaining;

        while (burst != 0u) {
            unsigned int sample;
            if (sample_position >= current_song.frame_count) {
                if (loop_enabled) {
                    sample_position = 0u;
                } else {
                    external_end_pending = 1;
                    break;
                }
            }
            if (current_song.bits_per_sample == 8u) {
                sample = current_song.data[sample_position];
                if (volume != VOLUME_MAX) {
                    int centered = ((int)sample - 128) * (int)volume;
                    centered /= (int)VOLUME_MAX;
                    sample = (unsigned int)(centered + 128);
                }
                sample *= 257u;
            } else {
                /* WAV and Helix MP3 output signed 16-bit PCM.  The PWM input
                   is unsigned offset-binary, so zero must map to 0x8000. */
                sample = read16(current_song.data + sample_position * 2u) ^
                         0x8000u;
                if (volume != VOLUME_MAX) {
                    int centered = ((int)sample - 32768) * (int)volume;
                    centered /= (int)VOLUME_MAX;
                    sample = (unsigned int)(centered + 32768);
                }
            }
            MUSIC_SAMPLE = sample;
            sample_position++;
            burst--;
        }
    }

    /* fifo_free == FIFO_DEPTH means that every submitted sample drained. */
    if (external_end_pending &&
        (MUSIC_STATUS >> 16) == AUDIO_FIFO_DEPTH) {
        external_end_pending = 0;
        music_set_playing(0);
        sample_position = 0u;
    }
}

void music_print_audio_status(void)
{
    unsigned int status = MUSIC_STATUS;

    putstr("Audio: ");
    putstr((status & 1u) != 0u ? "playing, " : "paused, ");
    putstr(!source_external ? "demo" : (source_mp3 ? "MP3" : "WAV"));
    putstr("\n  fifo_free=");
    putuint(status >> 16);
    putstr(" / ");
    putuint(AUDIO_FIFO_DEPTH);
    putstr(", underrun=");
    putuint((status >> 2) & 1u);
    putstr("\n  submitted=");
    putuint(sample_position);
    putstr(" / ");
    putuint(current_frames());
    putstr(" frames, rate=");
    putuint(current_rate());
    putstr(" Hz\n");
}

void music_tick(void)
{
    unsigned int now;

    mp3_decode_tick();
    now = timer_read_ms();

    if (!source_external) {
        if (music_is_playing()) {
            unsigned int elapsed = now - demo_last_ms;
            if (elapsed != 0u) {
                sample_position += elapsed * (DEMO_SAMPLE_RATE / 1000u);
                demo_last_ms = now;
                if (sample_position >= DEMO_FRAME_COUNT) {
                    if (loop_enabled)
                        sample_position %= DEMO_FRAME_COUNT;
                    else {
                        music_set_playing(0);
                        sample_position = 0u;
                    }
                }
            }
        } else {
            demo_last_ms = now;
        }
    }

    music_audio_tick();

    if (ui_active && now - last_ui_ms >= UI_REFRESH_MS) {
        last_ui_ms = now;
        present_playback_dynamic();
    }
}

void music_handle_key(unsigned int key_type, unsigned int key_ascii)
{
    int changed_track = 0;

    if (key_type == KEY_TYPE_ENTER) {
        /* Enter always pauses/resumes the selected source.  N/P are the
           explicit track-switching keys, including when leaving the demo. */
        music_set_playing(!music_is_playing());
    } else if (key_type == KEY_TYPE_LEFT || key_type == KEY_TYPE_UP ||
               (key_type == KEY_TYPE_CHAR &&
                (key_ascii == (unsigned int)'p' ||
                 key_ascii == (unsigned int)'P'))) {
        changed_track = music_next(-1) == MUSIC_LOAD_OK;
    } else if (key_type == KEY_TYPE_RIGHT || key_type == KEY_TYPE_DOWN ||
               (key_type == KEY_TYPE_CHAR &&
                (key_ascii == (unsigned int)'n' ||
                 key_ascii == (unsigned int)'N'))) {
        changed_track = music_next(1) == MUSIC_LOAD_OK;
    } else if (key_type == KEY_TYPE_CHAR &&
               (key_ascii == (unsigned int)'r' ||
                key_ascii == (unsigned int)'R')) {
        music_restart();
    } else if (key_type == KEY_TYPE_CHAR &&
               (key_ascii == (unsigned int)'l' ||
                key_ascii == (unsigned int)'L')) {
        loop_enabled = !loop_enabled;
    } else if (key_type == KEY_TYPE_CHAR &&
               (key_ascii == (unsigned int)'+' ||
                key_ascii == (unsigned int)'=')) {
        if (volume < VOLUME_MAX)
            volume++;
    } else if (key_type == KEY_TYPE_CHAR &&
               key_ascii == (unsigned int)'-') {
        if (volume != 0u)
            volume--;
    } else if (key_type == KEY_TYPE_CHAR &&
               (key_ascii == (unsigned int)'d' ||
                key_ascii == (unsigned int)'D')) {
        select_demo();
    } else {
        return;
    }

    if (changed_track) {
        music_open();
        return;
    }
    draw_dynamic();
    graphics_present_no_sync();
    draw_dynamic();
}
