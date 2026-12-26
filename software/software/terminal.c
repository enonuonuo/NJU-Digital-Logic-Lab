#include "sys.h"
#include "timer.h"
#include "terminal.h"
#include "calc.h"
#include "mtest.h"
#include "trig.h"
#include "ddrtest.h"
#include "romfs.h"
#include "ramfs.h"
#include "vi.h"
#include "music.h"
#include "video.h"
#include "qspi.h"
#include "mp3.h"
#include "persistence.h"
#include "desktop.h"
#include "media.h"
#include "dma.h"
#include "ifetch_test.h"
#include "tcc_loader.h"
#include "tasks.h"
#include "background.h"

#define DDR_STATUS  (*(volatile unsigned int *)0x00500000u)
#define DDR_CACHE   (*(volatile unsigned int *)0x00500008u)
#define DDR_ICACHE  (*(volatile unsigned int *)0x00500014u)

static int string_equal(const char *left, const char *right)
{
    while (*left != '\0' && *left == *right) {
        left++;
        right++;
    }

    return *left == *right;
}

static int is_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static char *skip_spaces(char *text)
{
    while (*text == ' ' || *text == '\t')
        text++;

    return text;
}

static void trim_trailing_spaces(char *text)
{
    char *end = text;

    while (*end != '\0')
        end++;

    while (end > text && (end[-1] == ' ' || end[-1] == '\t'))
        end--;

    *end = '\0';
}

static int parse_uint(const char *text, unsigned int *result)
{
    unsigned int value = 0;
    unsigned int digit;

    if (!is_digit(*text))
        return 0;

    while (is_digit(*text)) {
        digit = (unsigned int)(*text - '0');

        // Reject values exceeding 32-bit unsigned range.
        if (value > (0xffffffffu - digit) / 10u)
            return 0;

        value = value * 10u + digit;
        text++;
    }

    if (*text != '\0')
        return 0;

    *result = value;
    return 1;
}

static int parse_load_arguments(char *argument, unsigned int *size,
                                char **name)
{
    char *size_text;

    argument = skip_spaces(argument);
    size_text = argument;
    while (*argument != '\0' && *argument != ' ' && *argument != '\t')
        argument++;
    if (*argument != '\0') {
        *argument = '\0';
        *name = skip_spaces(argument + 1);
        if (**name == '\0')
            *name = 0;
    } else {
        *name = 0;
    }
    return parse_uint(size_text, size);
}

static char *default_media_name(unsigned int type)
{
    static char name[16];
    const char *prefix = type == MEDIA_TYPE_WAV ? "wav" :
                         (type == MEDIA_TYPE_MP3 ? "mp3" : "clip");
    const char *extension = type == MEDIA_TYPE_WAV ? ".wav" :
                            (type == MEDIA_TYPE_MP3 ? ".mp3" : ".rlv");
    unsigned int position = 0u;
    unsigned int index = 0u;

    while (prefix[index] != '\0') {
        name[position++] = prefix[index];
        index++;
    }
    name[position++] = (char)('1' + media_count(type));
    index = 0u;
    while (extension[index] != '\0') {
        name[position++] = extension[index];
        index++;
    }
    name[position] = '\0';
    return name;
}

static unsigned int fibonacci(unsigned int n)
{
    unsigned int previous = 0;
    unsigned int current = 1;
    unsigned int next;
    unsigned int index;

    for (index = 0; index < n; index++) {
        next = previous + current;
        previous = current;
        current = next;
    }

    return previous;
}

static void execute_fib(char *argument)
{
    unsigned int n;

    argument = skip_spaces(argument);

    if (!parse_uint(argument, &n) || n > 47u) {
        putstr("Usage: fib n (0 <= n <= 47)\n");
        return;
    }

    putstr("fib(");
    putuint(n);
    putstr(") = ");
    putuint(fibonacci(n));
    putch('\n');
}

static void execute_calc(char *argument)
{
    int result = 0;
    int status;
    char result_text[16];

    argument = skip_spaces(argument);
    if (*argument == '\0') {
        putstr("Usage: calc expression | calc sin 30\n");
        return;
    }

    status = calc_eval(argument, &result);

    switch (status) {
        case CALC_OK:
            calc_format_result(result, result_text);
            putstr("Result: ");
            putstr(result_text);
            putch('\n');
            break;
        case CALC_ERROR_DIV_ZERO:
            putstr("Divide by zero\n");
            break;
        case CALC_ERROR_RANGE:
            putstr("Number out of range\n");
            break;
        case CALC_ERROR_DEPTH:
            putstr("Expression too complex\n");
            break;
        default:
            putstr("Invalid expression\n");
            break;
    }
}

static void execute_tccload(char *argument)
{
    unsigned int size;
    int status;

    argument = skip_spaces(argument);
    if (!parse_uint(argument, &size)) {
        putstr("Usage: tccload file_size_in_bytes\n");
        return;
    }

    putstr("Ready for TinyCC payload: ");
    putuint(size);
    putstr(" bytes at 115200 8O1.\n");
    status = tcc_loader_load(size);
    if (status == TCC_LOAD_OK) {
        putstr("TinyCC loaded into DDR2. Try: tcc -v\n");
    } else if (status == TCC_LOAD_DDR) {
        putstr("tccload: DDR2 is not ready\n");
    } else if (status == TCC_LOAD_SIZE) {
        putstr("tccload: payload must be 16 bytes to 4 MiB\n");
    } else if (status == TCC_LOAD_TIMEOUT) {
        putstr("tccload: receive timeout\n");
    } else {
        putstr("tccload: UART FIFO overflow\n");
    }
}

static void execute_tcc(char *argument)
{
    int status;

    argument = skip_spaces(argument);
    if (*argument == '\0') {
        putstr("Usage: tcc -v | tcc -run /file.c [arguments]\n");
        return;
    }

    status = tcc_loader_execute(argument);
    if (status >= 0) {
        putstr("tcc: exit status ");
        putint(status);
        putch('\n');
    }
}

static void execute_tasks(void)
{
    unsigned int index;

    putstr("Tasks (FG/BG):\n");
    for (index = 0u; index < (unsigned int)TASK_COUNT; index++) {
        task_state state = tasks_get_state((task_id)index);
        putstr("  ");
        putstr(tasks_name((task_id)index));
        putstr(": ");
        putstr(state == TASK_FOREGROUND ? "FG\n" :
               (state == TASK_BACKGROUND ? "BG\n" : "stopped\n"));
    }
}

static void execute_bgload(char *argument)
{
    unsigned int size;
    int status;

    argument = skip_spaces(argument);
    if (!parse_uint(argument, &size)) {
        putstr("Usage: bgload file_size_in_bytes\n");
        return;
    }
    status = background_uart_load(size);
    if (status == BG_LOAD_OK)
        putstr("Background ready; use save to persist it.\n");
    else if (status == BG_LOAD_BAD_SIZE)
        putstr("bgload: maximum size is 1020 KiB\n");
    else if (status == BG_LOAD_DDR)
        putstr("bgload: DDR2 is not ready\n");
    else if (status == BG_LOAD_TIMEOUT)
        putstr("bgload: receive timeout\n");
    else if (status == BG_LOAD_OVERFLOW)
        putstr("bgload: UART FIFO overflow\n");
    else
        putstr("bgload: invalid 1024x768 PackBits background\n");
}

static void execute_wavload(char *argument)
{
    unsigned int size;
    char *name;
    int status;

    if (!parse_load_arguments(argument, &size, &name)) {
        putstr("Usage: wavload file_size_in_bytes [name.wav]\n");
        return;
    }
    if (name == 0)
        name = default_media_name(MEDIA_TYPE_WAV);

    putstr("Ready for ");
    putuint(size);
    putstr(" bytes at 115200 8O1; start the WAV sender now.\n");
    status = music_uart_load(size, name);

    switch (status) {
        case MUSIC_LOAD_OK:
            putstr("WAV added to the music library. Use save to persist it.\n");
            break;
        case MUSIC_LOAD_BAD_SIZE:
            putstr("wavload: size must be 12 bytes to 2 MiB\n");
            break;
        case MUSIC_LOAD_DDR:
            putstr("wavload: DDR2 is not ready\n");
            break;
        case MUSIC_LOAD_TIMEOUT:
            putstr("wavload: receive timeout\n");
            break;
        case MUSIC_LOAD_OVERFLOW:
            putstr("wavload: UART FIFO overflow\n");
            break;
        case MUSIC_LOAD_FULL:
            putstr("wavload: four-file limit or duplicate name\n");
            break;
        default:
            putstr("wavload: need mono PCM WAV, 8/16-bit, 4-48 kHz\n");
            music_wav_diagnose();
            break;
    }
}

static void execute_rlvload(char *argument)
{
    unsigned int size;
    char *name;
    int status;

    if (!parse_load_arguments(argument, &size, &name)) {
        putstr("Usage: rlvload file_size_in_bytes [name.rlv]\n");
        return;
    }
    if (name == 0)
        name = default_media_name(MEDIA_TYPE_RLV);

    putstr("Ready for ");
    putuint(size);
    putstr(" bytes at 115200 8O1; start the video sender now.\n");
    status = video_uart_load(size, name);

    switch (status) {
        case VIDEO_LOAD_OK:
            if (size > MEDIA_SLOT_CAPACITY)
                putstr("RLV loaded into the 32 MiB DDR temporary area (not persistent).\n");
            else
                putstr("RLV added to the video library. Use save to persist it.\n");
            break;
        case VIDEO_LOAD_BAD_SIZE:
            putstr("rlvload: size must be 40 bytes to 32 MiB\n");
            break;
        case VIDEO_LOAD_DDR:
            putstr("rlvload: DDR2 is not ready\n");
            break;
        case VIDEO_LOAD_TIMEOUT:
            putstr("rlvload: receive timeout\n");
            break;
        case VIDEO_LOAD_OVERFLOW:
            putstr("rlvload: UART FIFO overflow\n");
            break;
        case VIDEO_LOAD_FULL:
            putstr("rlvload: four-file limit or duplicate name\n");
            break;
        default:
            putstr("rlvload: invalid RLV1/RLV2 file or frame table\n");
            video_print_load_diagnosis();
            break;
    }
}

static void report_mp3_error(int status)
{
    switch (status) {
        case MP3_LOAD_BAD_SIZE:
            putstr("invalid file size\n");
            break;
        case MP3_LOAD_DDR:
            putstr("DDR2 is not ready\n");
            break;
        case MP3_LOAD_TIMEOUT:
            putstr("UART receive timeout\n");
            break;
        case MP3_LOAD_OVERFLOW:
            putstr("UART FIFO overflow\n");
            break;
        case MP3_LOAD_NO_TABLES:
            putstr("decoder tables are not loaded\n");
            break;
        case MP3_LOAD_CAPACITY:
            putstr("decoded PCM exceeds the 16 MiB output buffer\n");
            break;
        case MP3_LOAD_FULL:
            putstr("four-file limit, duplicate name, or file over 2 MiB\n");
            break;
        case MP3_LOAD_DECODE:
            putstr("Helix decoding failed; run mp3info\n");
            break;
        default:
            putstr("invalid or unsupported MP3 data\n");
            break;
    }
}

static void execute_mp3load(char *argument, int tables)
{
    unsigned int size;
    char *name = 0;
    int status;

    if (tables) {
        argument = skip_spaces(argument);
        if (!parse_uint(argument, &size)) {
            putstr("Usage: mp3tabload file_size_in_bytes\n");
            return;
        }
    } else if (!parse_load_arguments(argument, &size, &name)) {
        putstr("Usage: mp3load file_size_in_bytes [name.mp3]\n");
        return;
    }
    if (!tables && name == 0)
        name = default_media_name(MEDIA_TYPE_MP3);

    putstr("Ready for ");
    putuint(size);
    putstr(" bytes; start the binary UART sender now.\n");
    status = tables ? mp3_tables_uart_load(size) : mp3_uart_load(size, name);
    if (status == MP3_OK) {
        putstr(tables ? "MP3 decoder tables loaded.\n" :
                        "MP3 added to the library. Use mp3play [n] or save.\n");
    } else {
        putstr(tables ? "mp3tabload: " : "mp3load: ");
        report_mp3_error(status);
    }
}

static void execute_mp3play(char *argument)
{
    unsigned int index = 0u;
    int status;
    int valid_index = 1;

    argument = skip_spaces(argument);
    if (*argument != '\0')
        valid_index = parse_uint(argument, &index) && index >= 1u &&
                      index <= media_count(MEDIA_TYPE_MP3);
    if (!valid_index) {
        putstr("Usage: mp3play [1..file_count]\n");
        return;
    }

    putstr("Decoding MP3 into DDR2 PCM; this may take a while...\n");
    status = *argument == '\0' ? mp3_decode_and_play() :
                                 mp3_play_index(index - 1u);
    if (status == MP3_OK) {
        putstr("MP3 decode complete; playback started.\n");
        mp3_print_info();
    } else {
        putstr("mp3play: ");
        report_mp3_error(status);
    }
}

static void print_file_data(const unsigned char *data, unsigned int size)
{
    unsigned int index;

    for (index = 0u; index < size; index++)
        putch((char)data[index]);

    if (size == 0u || data[size - 1u] != (unsigned char)'\n')
        putch('\n');
}

static void print_romfs_file(const char *path)
{
    romfs_file file;

    if (romfs_open(path, &file) != 0) {
        putstr("cat: file not found: ");
        putstr(path);
        putch('\n');
        return;
    }

    print_file_data(file.data, file.size);
}

static void print_any_file(const char *path)
{
    ramfs_file ram_file;
    romfs_file rom_file;

    if (ramfs_open(path, &ram_file) == RAMFS_OK) {
        if (ram_file.state == RAMFS_STATE_DIRECTORY) {
            putstr("cat: is a directory: ");
            putstr(path);
            putch('\n');
            return;
        }
        print_file_data(ram_file.data, ram_file.size);
        return;
    }

    if (romfs_open(path, &rom_file) == 0) {
        print_file_data(rom_file.data, rom_file.size);
        return;
    }

    putstr("cat: file not found: ");
    putstr(path);
    putch('\n');
}

static void execute_cat(char *argument)
{
    argument = skip_spaces(argument);

    if (*argument == '\0') {
        putstr("Usage: cat /path\n");
        return;
    }

    print_any_file(argument);
}

static unsigned int text_length(const char *text)
{
    unsigned int length = 0u;

    while (text[length] != '\0')
        length++;

    return length;
}

static void report_ramfs_error(const char *operation, int status)
{
    putstr(operation);
    switch (status) {
        case RAMFS_EXISTS:
            putstr(": path already exists\n");
            break;
        case RAMFS_FULL:
            putstr(": no free file-system entries\n");
            break;
        case RAMFS_NO_PARENT:
            putstr(": parent directory not found\n");
            break;
        case RAMFS_NOT_READY:
            putstr(": DDR2 is not ready\n");
            break;
        default:
            putstr(": invalid path or operation failed\n");
            break;
    }
}

static void execute_create(char *argument, int directory)
{
    romfs_file rom_file;
    const char *operation = directory ? "mkdir" : "touch";
    int status;

    argument = skip_spaces(argument);
    if (*argument == '\0') {
        putstr(directory ? "Usage: mkdir /directory\n" :
                           "Usage: touch /path\n");
        return;
    }
    if (romfs_open(argument, &rom_file) == 0) {
        putstr(operation);
        putstr(": ROMFS path is read-only\n");
        return;
    }

    status = ramfs_create(argument, directory);
    if (status != RAMFS_OK) {
        report_ramfs_error(operation, status);
        return;
    }

    putstr(operation);
    putstr(": created ");
    putstr(argument);
    putch('\n');
}

static void execute_write(char *argument)
{
    romfs_file rom_file;
    char *path;
    char *text;
    unsigned int size;
    int status;

    argument = skip_spaces(argument);
    path = argument;
    while (*argument != '\0' && *argument != ' ' && *argument != '\t')
        argument++;

    if (*path == '\0') {
        putstr("Usage: write /path text\n");
        return;
    }

    if (*argument != '\0') {
        *argument = '\0';
        text = skip_spaces(argument + 1);
    } else {
        text = argument;
    }

    if (romfs_open(path, &rom_file) == 0) {
        putstr("write: ROMFS path is read-only\n");
        return;
    }

    if (!ramfs_exists(path)) {
        status = ramfs_create(path, 0);
        if (status != RAMFS_OK) {
            report_ramfs_error("write", status);
            return;
        }
    } else if (ramfs_is_dir(path)) {
        putstr("write: is a directory\n");
        return;
    }

    size = text_length(text);
    status = ramfs_write(path, (const unsigned char *)text, size);
    if (status != RAMFS_OK) {
        report_ramfs_error("write", status);
        return;
    }

    putstr("write: saved ");
    putuint(size);
    putstr(" bytes to ");
    putstr(path);
    putch('\n');
}

static void execute_remove(char *argument)
{
    romfs_file rom_file;
    int status;

    argument = skip_spaces(argument);
    if (*argument == '\0') {
        putstr("Usage: rm /path\n");
        return;
    }
    if (romfs_open(argument, &rom_file) == 0) {
        putstr("rm: ROMFS path is read-only\n");
        return;
    }

    status = ramfs_remove(argument);
    if (status != RAMFS_OK) {
        putstr("rm: not found, non-empty directory, or invalid path\n");
        return;
    }

    putstr("rm: removed ");
    putstr(argument);
    putch('\n');
}

static void execute_vi(char *argument)
{
    romfs_file rom_file;
    int status;

    argument = skip_spaces(argument);
    if (*argument == '\0') {
        putstr("Usage: vi /path\n");
        return;
    }
    if (romfs_open(argument, &rom_file) == 0) {
        putstr("vi: ROMFS path is read-only\n");
        return;
    }

    status = vi_open(argument);
    if (status != RAMFS_OK)
        report_ramfs_error("vi", status);
}

static void execute_fstest(void)
{
    int failed_check = ramfs_selftest();

    if (failed_check == 0) {
        putstr("fstest PASS: create, directory, read/write and remove\n");
    } else {
        putstr("fstest FAIL: check ");
        putint(failed_check);
        putch('\n');
    }
}

static void print_hex_byte(unsigned int value)
{
    static const char digits[] = "0123456789abcdef";

    putch(digits[(value >> 4) & 0xfu]);
    putch(digits[value & 0xfu]);
}

static void print_hex_word(unsigned int value)
{
    static const char digits[] = "0123456789abcdef";
    unsigned int shift;
    putstr("0x");
    for (shift = 28u; ; shift -= 4u) {
        putch(digits[(value >> shift) & 0xfu]);
        if (shift == 0u)
            break;
    }
}

static void report_qspi_error(int status)
{
    switch (status) {
        case QSPI_ERROR_TIMEOUT:
            putstr("QSPI timeout\n");
            break;
        case QSPI_ERROR_ID:
            putstr("QSPI invalid JEDEC ID (bus reads 0 or ff)\n");
            break;
        case QSPI_ERROR_VERIFY:
            putstr("QSPI data verification failed\n");
            break;
        case QSPI_ERROR_PROTECTED:
            putstr("QSPI write enable failed; Flash may be protected\n");
            break;
        default:
            putstr("QSPI invalid address or argument\n");
            break;
    }
}

static void execute_qspiid(void)
{
    unsigned int id = 0u;
    int status = qspi_read_jedec_id(&id);

    putstr("QSPI raw JEDEC ID: 0x");
    print_hex_byte(id >> 16);
    print_hex_byte(id >> 8);
    print_hex_byte(id);
    putch('\n');
    if (status != QSPI_OK) {
        report_qspi_error(status);
        return;
    }

    putstr("Expected 012018 for S25FL128S.\n");
}

static void execute_qspitest(void)
{
    int status;

    putstr("Erasing and writing 512 bytes in the user test sector...\n");
    status = qspi_write_and_verify();
    if (status == QSPI_OK) {
        putstr("qspitest PASS: erase, two page writes and readback\n");
        putstr("Power-cycle the board, then run qspicheck.\n");
    } else {
        putstr("qspitest FAIL: ");
        report_qspi_error(status);
    }
}

static void execute_qspicheck(void)
{
    int status = qspi_verify_saved_test();

    if (status == QSPI_OK) {
        putstr("qspicheck PASS: saved data survived without rewriting\n");
    } else {
        putstr("qspicheck FAIL: ");
        report_qspi_error(status);
    }
}

static void execute_help(char *argument)
{
    argument = skip_spaces(argument);
    if (*argument == '\0') {
        print_romfs_file("/docs/commands.txt");
    } else if (string_equal(argument, "basic")) {
        print_romfs_file("/docs/help_basic.txt");
    } else if (string_equal(argument, "calc")) {
        print_romfs_file("/docs/help_calc.txt");
    } else if (string_equal(argument, "fs")) {
        print_romfs_file("/docs/help_fs.txt");
    } else if (string_equal(argument, "media")) {
        print_romfs_file("/docs/help_media.txt");
    } else if (string_equal(argument, "test")) {
        print_romfs_file("/docs/help_test.txt");
    } else if (string_equal(argument, "all")) {
        print_romfs_file("/docs/help_basic.txt");
        print_romfs_file("/docs/help_calc.txt");
        print_romfs_file("/docs/help_fs.txt");
        print_romfs_file("/docs/help_media.txt");
        print_romfs_file("/docs/help_test.txt");
    } else {
        putstr("Usage: help [basic|calc|fs|media|test|all]\n");
    }
}

static void execute_assetcheck(void)
{
    unsigned int failures = desktop_asset_selftest();

    if (failures == 0u) {
        putstr("assetcheck PASS: background and all five icons are valid\n");
        return;
    }

    putstr("assetcheck FAIL: corrupt RLE resources, mask=");
    putuint(failures);
    putstr("\nReload main_d.hex; 1/2/4/8/32=icons, 16=background\n");
}

static void print_media_library(unsigned int type, const char *directory)
{
    media_item item;
    unsigned int index;
    unsigned int used;
    unsigned int capacity;

    for (index = 0u; index < media_count(type); index++) {
        if (media_stat(type, index, &item) != MEDIA_OK)
            continue;
        putstr("  ");
        putstr(directory);
        putstr(item.name);
        putstr("  ");
        putuint(item.size);
        putstr(" bytes\n");
    }
    if (type == MEDIA_TYPE_RLV) {
        const char *temp_name;
        unsigned int temp_size;
        if (video_temp_stat(&temp_name, &temp_size) == VIDEO_LOAD_OK) {
            putstr("  /temp/");
            putstr(temp_name);
            putstr("  ");
            putuint(temp_size);
            putstr(" bytes (volatile DDR)\n");
        }
    }
    if (media_usage(type, &used, &capacity) == MEDIA_OK) {
        putstr("  ");
        putstr(directory);
        putstr("space: ");
        putuint(used / 1024u);
        putstr(" KiB used, ");
        putuint((capacity - used) / 1024u);
        putstr(" KiB free, ");
        putuint(media_free_slots(type));
        putstr(" slots free\n");
    }
}

static void execute_ls(void)
{
    romfs_file rom_file;
    ramfs_file ram_file;
    unsigned int index;

    putstr("ROMFS files (read-only):\n");
    for (index = 0u; index < romfs_count(); index++) {
        if (romfs_stat(index, &rom_file) != 0)
            continue;
        putstr("  ");
        putstr(rom_file.path);
        putstr("  ");
        putuint(rom_file.size);
        putstr(" bytes\n");
    }

    putstr("RAMFS entries (DDR2, writable):\n");
    for (index = 0u; index < ramfs_count(); index++) {
        if (ramfs_stat(index, &ram_file) != RAMFS_OK)
            continue;
        putstr("  ");
        putstr(ram_file.path);
        if (ram_file.state == RAMFS_STATE_DIRECTORY) {
            putstr("  <dir>\n");
        } else {
            putstr("  ");
            putuint(ram_file.size);
            putstr(" bytes\n");
        }
    }

    putstr("Persistent media libraries:\n");
    print_media_library(MEDIA_TYPE_WAV, "/music/");
    print_media_library(MEDIA_TYPE_MP3, "/music/");
    print_media_library(MEDIA_TYPE_RLV, "/video/");
}

static void execute_cacheinfo(void)
{
    unsigned int status = DDR_CACHE;
    unsigned int instruction_status = DDR_ICACHE;

    putstr("D-Cache: 1 KiB, direct-mapped, 64 lines x 16 bytes\n");
    putstr("  Policy: read allocate, write-through, write invalidate\n");
    putstr("  Hits: ");
    putuint(status >> 16);
    putstr(", misses: ");
    putuint(status & 0xffffu);
    putstr("\nI-Cache: 1 KiB, direct-mapped, 64 lines x 16 bytes\n");
    putstr("  Policy: DDR read allocate, explicit invalidate after code writes\n");
    putstr("  Hits: ");
    putuint(instruction_status >> 16);
    putstr(", misses: ");
    putuint(instruction_status & 0xffffu);
    putch('\n');
}

static void execute_cachetest(void)
{
    volatile unsigned int *first = (volatile unsigned int *)0x10001000u;
    volatile unsigned int *conflict = (volatile unsigned int *)0x10001400u;
    unsigned int before = DDR_CACHE;
    unsigned int after;
    unsigned int first_value;
    unsigned int second_value;
    unsigned int hit_delta;
    unsigned int miss_delta;

    if ((DDR_STATUS & 1u) == 0u) {
        putstr("cachetest FAIL: DDR2 is not ready\n");
        return;
    }

    /* Both addresses use cache index zero.  Reading the conflict line first
       guarantees that the following first-line read must refill from DDR. */
    *first = 0xc0010001u;
    *conflict = 0xc0020002u;
    if (*conflict != 0xc0020002u) {
        putstr("cachetest FAIL: conflict-line data mismatch\n");
        return;
    }
    first_value = *first;
    second_value = *first;
    after = DDR_CACHE;
    hit_delta = ((after >> 16) + 65536u - (before >> 16)) & 0xffffu;
    miss_delta = ((after & 0xffffu) + 65536u -
                  (before & 0xffffu)) & 0xffffu;

    if (first_value == 0xc0010001u && second_value == first_value &&
        hit_delta >= 1u && miss_delta >= 1u) {
        putstr("cachetest PASS: repeated read hit, conflict refill, data valid\n");
    } else {
        putstr("cachetest FAIL: data or hit/miss counters mismatch\n");
    }
    putstr("  hits +");
    putuint(hit_delta);
    putstr(", misses +");
    putuint(miss_delta);
    putch('\n');
}

static void execute_dmainfo(void)
{
    unsigned int status = dma_status();

    putstr("Generic DMA: copy/fill/PackBits RLE, 16-word write bursts\n");
    putstr("  Status: ");
    putstr((status & DMA_STATUS_BUSY) != 0u ? "busy" :
           ((status & DMA_STATUS_ERROR) != 0u ? "error" : "idle/done"));
    putstr("\n  Last cycles: ");
    putuint(dma_cycles());
    putstr(", input bytes: ");
    putuint(dma_bytes_read());
    putstr(", output bytes: ");
    putuint(dma_bytes_written());
    putch('\n');
    {
        unsigned int debug = dma_debug();
        putstr("  State: ");
        putuint(debug & 0xfu);
        putstr(", AR(valid/ready): ");
        putuint((debug >> 4) & 1u);
        putch('/');
        putuint((debug >> 5) & 1u);
        putstr(", R(valid/ready): ");
        putuint((debug >> 6) & 1u);
        putch('/');
        putuint((debug >> 7) & 1u);
        putstr("\n  AW(valid/ready): ");
        putuint((debug >> 8) & 1u);
        putch('/');
        putuint((debug >> 9) & 1u);
        putstr(", W(valid/ready): ");
        putuint((debug >> 10) & 1u);
        putch('/');
        putuint((debug >> 11) & 1u);
        putstr(", B(valid/ready): ");
        putuint((debug >> 12) & 1u);
        putch('/');
        putuint((debug >> 13) & 1u);
        putstr("\n  Read address: ");
        print_hex_word(dma_read_address());
        putstr(", source left: ");
        putuint(dma_source_remaining());
        putstr(", output left: ");
        putuint(dma_output_remaining());
        putch('\n');
    }
}

static int dma_test_fail(int check)
{
    putstr("dmatest FAIL: check ");
    putint(check);
    putstr(", DMA status=");
    putuint(dma_status());
    putch('\n');
    return check;
}

static void execute_dmatest(void)
{
    volatile unsigned char *source =
        (volatile unsigned char *)0x10f00000u;
    volatile unsigned char *copy_destination =
        (volatile unsigned char *)0x10f01000u;
    volatile unsigned char *fill_destination =
        (volatile unsigned char *)0x10f02000u;
    volatile unsigned char *rle_destination =
        (volatile unsigned char *)0x10f03000u;
    unsigned int index;
    int status;

    if ((DDR_STATUS & 1u) == 0u) {
        putstr("dmatest FAIL: DDR2 is not ready\n");
        return;
    }

    for (index = 0u; index < 137u; index++)
        source[1u + index] = (unsigned char)(index * 37u + 11u);
    status = dma_start(DMA_MODE_COPY, 0x00f00001u, 0x00f01000u,
                       137u, 0u, 0u);
    if (status != DMA_OK || dma_wait(1000u) != DMA_OK) {
        dma_test_fail(1);
        return;
    }
    for (index = 0u; index < 137u; index++) {
        if (copy_destination[index] != (unsigned char)(index * 37u + 11u)) {
            dma_test_fail(2);
            return;
        }
    }
    if (dma_bytes_read() != 137u || dma_bytes_written() != 137u) {
        dma_test_fail(3);
        return;
    }

    status = dma_start(DMA_MODE_FILL, 0u, 0x00f02000u,
                       70u, 0u, 0xa1b2c3d4u);
    if (status != DMA_OK || dma_wait(1000u) != DMA_OK) {
        dma_test_fail(4);
        return;
    }
    for (index = 0u; index < 70u; index++) {
        unsigned int shift = (index & 3u) * 8u;
        if (fill_destination[index] !=
            (unsigned char)(0xa1b2c3d4u >> shift)) {
            dma_test_fail(5);
            return;
        }
    }

    source[0x203u] = 127u;
    for (index = 0u; index < 128u; index++)
        source[0x204u + index] = (unsigned char)(index * 13u + 7u);
    source[0x284u] = 185u;
    source[0x285u] = 0xe7u;
    status = dma_start(DMA_MODE_RLE, 0x00f00203u, 0x00f03000u,
                       131u, 200u, 0u);
    if (status != DMA_OK || dma_wait(1000u) != DMA_OK) {
        dma_test_fail(6);
        return;
    }
    for (index = 0u; index < 200u; index++) {
        unsigned char expected = index < 128u ?
            (unsigned char)(index * 13u + 7u) : 0xe7u;
        if (rle_destination[index] != expected) {
            dma_test_fail(7);
            return;
        }
    }
    if (dma_bytes_read() != 131u || dma_bytes_written() != 200u) {
        dma_test_fail(8);
        return;
    }

    putstr("dmatest PASS: unaligned copy, fill, RLE, counters and cache coherence\n");
    putstr("  Last RLE transfer: ");
    putuint(dma_cycles());
    putstr(" cycles, 131 compressed bytes -> 200 output bytes\n");
}

static void execute_sysinfo(void)
{
    putstr("System information:\n");
    putstr("  CPU: RV32IM, 50 MHz\n");
    putstr("  Instruction BRAM: 256 KiB\n");
    putstr("  Data BRAM: 128 KiB\n");
    putstr("  DDR2: 128 MiB, ");
    putstr((DDR_STATUS & 1u) != 0u ? "calibrated\n" : "not ready\n");
    putstr("  D-Cache: 1 KiB, 64 lines, write-through\n");
    putstr("  I-Cache: 1 KiB, 64 lines, DDR executable\n");
    putstr("  Generic DMA: copy, fill, PackBits RLE, AXI4 bursts\n");
    putstr("  ROMFS: ");
    putuint(romfs_count());
    putstr(" files\n");
    putstr("  RAMFS: ");
    putuint(ramfs_count());
    putstr(" entries, 32-entry / 16 KiB-per-file limit\n");
    putstr("  Media: ");
    putuint(media_count(MEDIA_TYPE_WAV));
    putstr(" WAV, ");
    putuint(media_count(MEDIA_TYPE_MP3));
    putstr(" MP3, ");
    putuint(media_count(MEDIA_TYPE_RLV));
    putstr(" RLV\n");
    putstr("  Graphics: 1024x768@60 Hz, RGB332 in DDR2\n");
    putstr("  UART: 115200 baud, 8O1\n");
    putstr("  Uptime: ");
    putuint(timer_read_ms() / 1000u);
    putstr(" s\n");
}

typedef struct {
    unsigned int matches;
    unsigned int common_length;
    char common[64];
} completion_state;

static const char *const command_names[] = {
    "hello", "time", "help", "sysinfo", "ls", "clear", "cat",
    "mkdir", "touch", "write", "rm", "vi", "fstest", "fib",
    "calc", "calctest", "mtest", "trigtest", "ddrtest", "wavload",
    "rlvload", "qspiid", "qspitest", "qspicheck", "save", "restore",
    "mp3tabload", "mp3load", "mp3play", "mp3info", "assetcheck",
    "cacheinfo", "cachetest", "dmainfo", "dmatest", "astat",
    "ifetest", "tccload", "tcc", "tasks", "bgload"
};

static void completion_add(completion_state *state, const char *candidate,
                           const char *prefix, unsigned int prefix_length)
{
    unsigned int index = 0u;

    while (index < prefix_length && candidate[index] == prefix[index])
        index++;
    if (index != prefix_length)
        return;

    if (state->matches == 0u) {
        while (candidate[state->common_length] != '\0' &&
               state->common_length < 63u) {
            state->common[state->common_length] =
                candidate[state->common_length];
            state->common_length++;
        }
        state->common[state->common_length] = '\0';
    } else {
        index = 0u;
        while (index < state->common_length && candidate[index] != '\0' &&
               state->common[index] == candidate[index])
            index++;
        state->common_length = index;
        state->common[index] = '\0';
    }

    state->matches++;
}

static int path_completion_command(const char *command,
                                   unsigned int command_length)
{
    static const char *const names[] = {"cat", "rm", "vi", "write", "touch", "tcc"};
    unsigned int index;
    unsigned int position;

    for (index = 0u; index < (unsigned int)(sizeof(names) / sizeof(names[0]));
         index++) {
        position = 0u;
        while (position < command_length && names[index][position] != '\0' &&
               command[position] == names[index][position])
            position++;
        if (position == command_length && names[index][position] == '\0')
            return 1;
    }

    return 0;
}

unsigned int terminal_complete(char *line, unsigned int *length,
                               unsigned int *cursor, unsigned int capacity)
{
    completion_state state;
    unsigned int token_start = *length;
    unsigned int prefix_length;
    unsigned int index;
    unsigned int command_length = 0u;
    int complete_path = 0;

    if (*cursor != *length)
        return 0u;

    state.matches = 0u;
    state.common_length = 0u;
    state.common[0] = '\0';

    while (token_start != 0u && line[token_start - 1u] != ' ' &&
           line[token_start - 1u] != '\t')
        token_start--;

    prefix_length = *length - token_start;
    if (token_start != 0u) {
        while (command_length < 15u && line[command_length] != '\0' &&
               line[command_length] != ' ' && line[command_length] != '\t')
            command_length++;
        complete_path = path_completion_command(line, command_length);
    }

    if (token_start == 0u) {
        for (index = 0u;
             index < (unsigned int)(sizeof(command_names) /
                                    sizeof(command_names[0])); index++) {
            completion_add(&state, command_names[index], line,
                           prefix_length);
        }
    } else if (complete_path) {
        romfs_file rom_file;
        ramfs_file ram_file;

        for (index = 0u; index < romfs_count(); index++) {
            if (romfs_stat(index, &rom_file) == 0) {
                completion_add(&state, rom_file.path, line + token_start,
                               prefix_length);
            }
        }
        for (index = 0u; index < ramfs_count(); index++) {
            if (ramfs_stat(index, &ram_file) == RAMFS_OK) {
                completion_add(&state, ram_file.path, line + token_start,
                               prefix_length);
            }
        }
    }

    if (state.matches == 0u)
        return 0u;

    if (state.common_length > prefix_length &&
        *length + state.common_length - prefix_length < capacity) {
        for (index = prefix_length; index < state.common_length; index++) {
            line[*length] = state.common[index];
            (*length)++;
        }
        line[*length] = '\0';
    }

    if (state.matches == 1u && *length + 1u < capacity) {
        int directory = complete_path && ramfs_is_dir(line + token_start);
        line[*length] = directory ? '/' : ' ';
        (*length)++;
        line[*length] = '\0';
    }

    *cursor = *length;
    return state.matches;
}

void terminal_execute(char *line)
{
    char *command = skip_spaces(line);

    trim_trailing_spaces(command);

    if (*command == '\0')
        return;

    if (string_equal(command, "hello")) {
        putstr("Hello World!\n");
        return;
    }

    if (string_equal(command, "time")) {
        putstr("Time: ");
        putuint(timer_read_ms());
        putstr(" ms\n");
        return;
    }

    if (command[0] == 'h' && command[1] == 'e' && command[2] == 'l' &&
        command[3] == 'p' &&
        (command[4] == '\0' || command[4] == ' ' || command[4] == '\t')) {
        execute_help(command + 4);
        return;
    }

    if (string_equal(command, "sysinfo")) {
        execute_sysinfo();
        return;
    }

    if (string_equal(command, "ls")) {
        execute_ls();
        return;
    }

    if (string_equal(command, "clear")) {
        vga_init();
        return;
    }

    if (string_equal(command, "fstest")) {
        execute_fstest();
        return;
    }

    if (command[0] == 'm' && command[1] == 'k' && command[2] == 'd' &&
        command[3] == 'i' && command[4] == 'r' &&
        (command[5] == '\0' || command[5] == ' ' || command[5] == '\t')) {
        execute_create(command + 5, 1);
        return;
    }

    if (command[0] == 't' && command[1] == 'o' && command[2] == 'u' &&
        command[3] == 'c' && command[4] == 'h' &&
        (command[5] == '\0' || command[5] == ' ' || command[5] == '\t')) {
        execute_create(command + 5, 0);
        return;
    }

    if (command[0] == 'w' && command[1] == 'r' && command[2] == 'i' &&
        command[3] == 't' && command[4] == 'e' &&
        (command[5] == '\0' || command[5] == ' ' || command[5] == '\t')) {
        execute_write(command + 5);
        return;
    }

    if (command[0] == 'r' && command[1] == 'm' &&
        (command[2] == '\0' || command[2] == ' ' || command[2] == '\t')) {
        execute_remove(command + 2);
        return;
    }

    if (command[0] == 'v' && command[1] == 'i' &&
        (command[2] == '\0' || command[2] == ' ' || command[2] == '\t')) {
        execute_vi(command + 2);
        return;
    }

    if (command[0] == 'c' && command[1] == 'a' && command[2] == 't' &&
        (command[3] == '\0' || command[3] == ' ' || command[3] == '\t')) {
        execute_cat(command + 3);
        return;
    }

    if (command[0] == 't' && command[1] == 'c' && command[2] == 'c' &&
        command[3] == 'l' && command[4] == 'o' && command[5] == 'a' &&
        command[6] == 'd' &&
        (command[7] == '\0' || command[7] == ' ' || command[7] == '\t')) {
        execute_tccload(command + 7);
        return;
    }

    if (command[0] == 't' && command[1] == 'c' && command[2] == 'c' &&
        (command[3] == '\0' || command[3] == ' ' || command[3] == '\t')) {
        execute_tcc(command + 3);
        return;
    }

    if (command[0] == 't' && command[1] == 'a' && command[2] == 's' &&
        command[3] == 'k' && command[4] == 's' && command[5] == '\0') {
        execute_tasks();
        return;
    }

    if (command[0] == 'b' && command[1] == 'g' && command[2] == 'l' &&
        command[3] == 'o' && command[4] == 'a' && command[5] == 'd' &&
        (command[6] == '\0' || command[6] == ' ' || command[6] == '\t')) {
        execute_bgload(command + 6);
        return;
    }

    if (command[0] == 'w' && command[1] == 'a' && command[2] == 'v' &&
        command[3] == 'l' && command[4] == 'o' && command[5] == 'a' &&
        command[6] == 'd' &&
        (command[7] == '\0' || command[7] == ' ' || command[7] == '\t')) {
        execute_wavload(command + 7);
        return;
    }

    if (command[0] == 'r' && command[1] == 'l' && command[2] == 'v' &&
        command[3] == 'l' && command[4] == 'o' && command[5] == 'a' &&
        command[6] == 'd' &&
        (command[7] == '\0' || command[7] == ' ' || command[7] == '\t')) {
        execute_rlvload(command + 7);
        return;
    }

    // Accept both "fib 10" and "fib10".
    if (command[0] == 'f' && command[1] == 'i' && command[2] == 'b' &&
        (command[3] == '\0' || command[3] == ' ' ||
         command[3] == '\t' || is_digit(command[3]))) {
        execute_fib(command + 3);
        return;
    }

    if (string_equal(command, "mtest")) {
        mtest_run();
        return;
    }

    if (string_equal(command, "ddrtest")) {
        ddrtest_run();
        return;
    }

    if (string_equal(command, "cacheinfo")) {
        execute_cacheinfo();
        return;
    }

    if (string_equal(command, "cachetest")) {
        execute_cachetest();
        return;
    }

    if (string_equal(command, "ifetest")) {
        ifetch_test_run();
        return;
    }

    if (string_equal(command, "dmainfo")) {
        execute_dmainfo();
        return;
    }

    if (string_equal(command, "dmatest")) {
        execute_dmatest();
        return;
    }

    if (string_equal(command, "astat")) {
        music_print_audio_status();
        return;
    }

    if (string_equal(command, "qspiid")) {
        execute_qspiid();
        return;
    }

    if (string_equal(command, "qspitest")) {
        execute_qspitest();
        return;
    }

    if (string_equal(command, "qspicheck")) {
        execute_qspicheck();
        return;
    }

    if (string_equal(command, "assetcheck")) {
        execute_assetcheck();
        return;
    }

    if (string_equal(command, "save")) {
        persistence_save_all();
        return;
    }

    if (string_equal(command, "restore")) {
        persistence_restore_all();
        return;
    }

    if (command[0] == 'm' && command[1] == 'p' && command[2] == '3' &&
        command[3] == 'p' && command[4] == 'l' && command[5] == 'a' &&
        command[6] == 'y' &&
        (command[7] == '\0' || command[7] == ' ' || command[7] == '\t')) {
        execute_mp3play(command + 7);
        return;
    }

    if (string_equal(command, "mp3info")) {
        mp3_print_info();
        return;
    }

    if (command[0] == 'm' && command[1] == 'p' && command[2] == '3' &&
        command[3] == 't' && command[4] == 'a' && command[5] == 'b' &&
        command[6] == 'l' && command[7] == 'o' && command[8] == 'a' &&
        command[9] == 'd' &&
        (command[10] == '\0' || command[10] == ' ' || command[10] == '\t')) {
        execute_mp3load(command + 10, 1);
        return;
    }

    if (command[0] == 'm' && command[1] == 'p' && command[2] == '3' &&
        command[3] == 'l' && command[4] == 'o' && command[5] == 'a' &&
        command[6] == 'd' &&
        (command[7] == '\0' || command[7] == ' ' || command[7] == '\t')) {
        execute_mp3load(command + 7, 0);
        return;
    }

    if (string_equal(command, "calctest")) {
        int failed_check = calc_selftest();

        if (failed_check == 0) {
            putstr("calctest PASS: 21 calculator checks\n");
        } else {
            putstr("calctest FAIL: check ");
            putint(failed_check);
            putch('\n');
        }
        return;
    }

    if (string_equal(command, "trigtest")) {
        int failed_check = trig_selftest();

        if (failed_check == 0) {
            putstr("trigtest PASS: 32 sine/cosine checks\n");
        } else {
            putstr("trigtest FAIL: check ");
            putint(failed_check);
            putch('\n');
        }
        return;
    }

    if (command[0] == 'c' && command[1] == 'a' &&
        command[2] == 'l' && command[3] == 'c' &&
        (command[4] == '\0' || command[4] == ' ' || command[4] == '\t')) {
        execute_calc(command + 4);
        return;
    }

    putstr("UnknownCommand\n");
}
