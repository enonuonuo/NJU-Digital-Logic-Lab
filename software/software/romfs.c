#include "romfs.h"

static const unsigned char readme_data[] =
    "Lab12 ROMFS Readme\n"
    "==================\n"
    "This is a small read-only file system built into the program image.\n"
    "Files are opened by an absolute path and returned as data plus size.\n"
    "A writable DDR2 RAMFS is available alongside this read-only ROMFS.\n"
    "\n"
    "Useful first commands:\n"
    "  help\n"
    "  sysinfo\n"
    "  ls\n"
    "  cat /docs/commands.txt\n"
    "  ddrtest\n"
    "\n"
    "The DDR2 window is 0x10000000-0x17ffffff (128 MiB).\n"
    "ROMFS itself remains in the existing data BRAM and needs no SD card.\n";

static const unsigned char commands_data[] =
    "Help categories (no long scrolling required):\n"
    "  help basic               Basic commands and keyboard controls\n"
    "  help calc                Calculator and Fibonacci\n"
    "  help fs                  Files and persistent storage\n"
    "  help media               Audio, video and UART loading\n"
    "  help test                DDR, cache and self-tests\n"
    "  help all                 Print every category\n";

static const unsigned char help_basic_data[] =
    "Basic commands:\n"
    "  help [category]          Classified help\n"
    "  hello  time  sysinfo  clear\n"
    "  Tab: complete; arrows: move input cursor\n"
    "  Esc: background; tasks: list applications\n"
    "Desktop: Enter resumes; X/Backspace closes.\n"
    "TinyCC:\n"
    "  tccload bytes            Receive compiler payload\n"
    "  tcc -v                   Compiler version\n"
    "  Code app: N creates /main.c; E edits; R runs\n";

static const unsigned char help_calc_data[] =
    "Calculator:\n"
    "  fib n                    Fibonacci, 0 <= n <= 47\n"
    "  calc expression          Example: calc 2*(3+4)\n"
    "  calc sin 30              Also cos/tan; degrees, Q16.16\n"
    "  calc sin(30)+cos(60)     Parenthesized form also works\n";

static const unsigned char help_fs_data[] =
    "File system (ROMFS read-only, RAMFS writable):\n"
    "  ls                       List files, directories and free space\n"
    "  cat /path                Print a text file\n"
    "  mkdir /path              Create a directory\n"
    "  touch /path              Create an empty file\n"
    "  write /path text         Create or overwrite a text file\n"
    "  rm /path                 Remove a file or empty directory\n"
    "  vi /path                 Esc: commands; Esc again: desktop\n"
    "  Files icon: open or delete text, audio and video\n"
    "Persistent storage:\n"
    "  bgload bytes             Load the full 1024x768 desktop background\n"
    "  save                     Save background, RAMFS and all media\n"
    "  restore                  Restore RAMFS, tables and media\n"
    "  qspiid                   Read Flash JEDEC ID\n"
    "  qspitest / qspicheck     Write and verify the Flash test sector\n";

static const unsigned char help_media_data[] =
    "Multimedia (four persistent files per format, 2 MiB per file):\n"
    "  wavload bytes [name]     Receive mono PCM WAV, 8/16-bit\n"
    "  rlvload bytes [name]     RLV video; >2 MiB uses 32 MiB volatile DDR\n"
    "  RLV2: 1024x576 windowed or 1024x768 full-screen, RGB332, 24 fps\n"
    "  mp3tabload bytes         Load Helix tables (first use)\n"
    "  mp3load bytes [name]     Receive an MP3 file\n"
    "  mp3play [n]              Decode selected/numbered MP3 and play\n"
    "  mp3info                  Show decoder and PCM information\n"
    "  Music: arrows or N/P switch tracks; +/- adjust volume\n"
    "  Video: arrows or N/P switch clips; Enter pauses\n";

static const unsigned char help_test_data[] =
    "Diagnostics and tests:\n"
    "  cacheinfo                Show D-Cache and I-Cache counters\n"
    "  cachetest                Verify D-Cache hits and invalidation\n"
    "  ifetest                  Execute a generated function from DDR2\n"
    "  dmainfo                  Show generic DMA status and counters\n"
    "  dmatest                  Test DMA copy, fill and RLE modes\n"
    "  astat                    Show PCM FIFO and underrun status\n"
    "  calctest  trigtest  mtest  ddrtest  fstest  assetcheck\n";

static const unsigned char tcc_stddef_data[] =
    "#ifndef _STDDEF_H\n#define _STDDEF_H\n"
    "typedef __SIZE_TYPE__ size_t;\n"
    "typedef __PTRDIFF_TYPE__ ptrdiff_t;\n"
    "typedef __PTRDIFF_TYPE__ ssize_t;\n"
    "typedef __WCHAR_TYPE__ wchar_t;\n"
    "#ifndef NULL\n#define NULL ((void*)0)\n#endif\n"
    "#define offsetof(type, field) ((size_t)&((type *)0)->field)\n"
    "#endif\n";

static const unsigned char tcc_stdarg_data[] =
    "#ifndef _STDARG_H\n#define _STDARG_H\n"
    "typedef __builtin_va_list va_list;\n"
    "#define va_start __builtin_va_start\n"
    "#define va_arg __builtin_va_arg\n"
    "#define va_copy __builtin_va_copy\n"
    "#define va_end __builtin_va_end\n"
    "typedef va_list __gnuc_va_list;\n"
    "#endif\n";

static const unsigned char tcc_stdio_data[] =
    "#ifndef _STDIO_H\n#define _STDIO_H\n#include <stddef.h>\n"
    "typedef struct __FILE FILE;\n#define EOF (-1)\n"
    "extern FILE *stdin;\nextern FILE *stdout;\nextern FILE *stderr;\n"
    "int printf(const char *format, ...);\n"
    "int fprintf(FILE *stream, const char *format, ...);\n"
    "int sprintf(char *str, const char *format, ...);\n"
    "int snprintf(char *str, size_t size, const char *format, ...);\n"
    "int putchar(int c);\nint puts(const char *s);\n"
    "int fputs(const char *s, FILE *stream);\n"
    "int fputc(int c, FILE *stream);\n"
    "FILE *fopen(const char *path, const char *mode);\n"
    "int fclose(FILE *stream);\nint fflush(FILE *stream);\n"
    "size_t fread(void *ptr, size_t size, size_t count, FILE *stream);\n"
    "size_t fwrite(const void *ptr, size_t size, size_t count, FILE *stream);\n"
    "#endif\n";

static const unsigned char tcc_stdlib_data[] =
    "#ifndef _STDLIB_H\n#define _STDLIB_H\n#include <stddef.h>\n"
    "void *malloc(size_t size);\nvoid *calloc(size_t n, size_t size);\n"
    "void *realloc(void *ptr, size_t size);\nvoid free(void *ptr);\n"
    "void exit(int status);\nint atoi(const char *text);\n"
    "long strtol(const char *text, char **end, int base);\n"
    "unsigned long strtoul(const char *text, char **end, int base);\n"
    "long long strtoll(const char *text, char **end, int base);\n"
    "unsigned long long strtoull(const char *text, char **end, int base);\n"
    "#endif\n";

static const unsigned char tcc_string_data[] =
    "#ifndef _STRING_H\n#define _STRING_H\n#include <stddef.h>\n"
    "void *memcpy(void *dest, const void *src, size_t n);\n"
    "void *memmove(void *dest, const void *src, size_t n);\n"
    "void *memset(void *dest, int c, size_t n);\n"
    "int memcmp(const void *a, const void *b, size_t n);\n"
    "size_t strlen(const char *s);\n"
    "int strcmp(const char *a, const char *b);\n"
    "int strncmp(const char *a, const char *b, size_t n);\n"
    "char *strcpy(char *dest, const char *src);\n"
    "char *strncpy(char *dest, const char *src, size_t n);\n"
    "char *strchr(const char *s, int c);\nchar *strrchr(const char *s, int c);\n"
    "#endif\n";

static const unsigned char tcc_stdbool_data[] =
    "#ifndef _STDBOOL_H\n#define _STDBOOL_H\n"
    "#define bool _Bool\n#define true 1\n#define false 0\n#endif\n";

static const unsigned char tcc_stdint_data[] =
    "#ifndef _STDINT_H\n#define _STDINT_H\n"
    "typedef signed char int8_t;\ntypedef unsigned char uint8_t;\n"
    "typedef short int16_t;\ntypedef unsigned short uint16_t;\n"
    "typedef int int32_t;\ntypedef unsigned int uint32_t;\n"
    "typedef long long int64_t;\ntypedef unsigned long long uint64_t;\n"
    "typedef int intptr_t;\ntypedef unsigned int uintptr_t;\n"
    "#endif\n";

static const romfs_file files[] = {
    {"/readme.txt", readme_data, sizeof(readme_data) - 1u},
    {"/docs/commands.txt", commands_data, sizeof(commands_data) - 1u},
    {"/docs/help_basic.txt", help_basic_data, sizeof(help_basic_data) - 1u},
    {"/docs/help_calc.txt", help_calc_data, sizeof(help_calc_data) - 1u},
    {"/docs/help_fs.txt", help_fs_data, sizeof(help_fs_data) - 1u},
    {"/docs/help_media.txt", help_media_data, sizeof(help_media_data) - 1u},
    {"/docs/help_test.txt", help_test_data, sizeof(help_test_data) - 1u},
    {"/tcc/include/stddef.h", tcc_stddef_data, sizeof(tcc_stddef_data) - 1u},
    {"/tcc/include/stdarg.h", tcc_stdarg_data, sizeof(tcc_stdarg_data) - 1u},
    {"/tcc/include/stdio.h", tcc_stdio_data, sizeof(tcc_stdio_data) - 1u},
    {"/tcc/include/stdlib.h", tcc_stdlib_data, sizeof(tcc_stdlib_data) - 1u},
    {"/tcc/include/string.h", tcc_string_data, sizeof(tcc_string_data) - 1u},
    {"/tcc/include/stdbool.h", tcc_stdbool_data, sizeof(tcc_stdbool_data) - 1u},
    {"/tcc/include/stdint.h", tcc_stdint_data, sizeof(tcc_stdint_data) - 1u}
};

static int path_equal(const char *left, const char *right)
{
    while (*left != '\0' && *left == *right) {
        left++;
        right++;
    }

    return *left == *right;
}

unsigned int romfs_count(void)
{
    return (unsigned int)(sizeof(files) / sizeof(files[0]));
}

int romfs_stat(unsigned int index, romfs_file *file)
{
    if (index >= romfs_count() || file == 0)
        return -1;

    *file = files[index];
    return 0;
}

int romfs_open(const char *path, romfs_file *file)
{
    unsigned int index;

    if (path == 0 || file == 0 || path[0] != '/')
        return -1;

    for (index = 0u; index < romfs_count(); index++) {
        if (path_equal(path, files[index].path)) {
            *file = files[index];
            return 0;
        }
    }

    return -1;
}
