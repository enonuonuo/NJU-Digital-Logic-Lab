#include "persistence.h"
#include "flash_blob.h"
#include "ramfs.h"
#include "music.h"
#include "video.h"
#include "mp3.h"
#include "sys.h"
#include "background.h"
#include "tcc_loader.h"

static void report_save(const char *name, int status)
{
    putstr("  ");
    putstr(name);
    putstr(": ");
    if (status == FLASH_BLOB_OK)
        putstr("saved\n");
    else if (status == FLASH_BLOB_EMPTY)
        putstr("not loaded, skipped\n");
    else
        putstr("SAVE FAILED\n");
}

static void report_restore(const char *name, int status)
{
    putstr("  ");
    putstr(name);
    putstr(": ");
    if (status == FLASH_BLOB_OK)
        putstr("restored\n");
    else if (status == FLASH_BLOB_EMPTY)
        putstr("no saved copy\n");
    else
        putstr("RESTORE FAILED\n");
}

void persistence_save_all(void)
{
    putstr("Saving persistent data to QSPI Flash:\n");
    report_save("RAMFS", ramfs_save_flash());
    report_save("Background", background_save_flash());
    report_save("MP3 tables", mp3_save_tables_flash());
    report_save("TinyCC", tcc_loader_save_flash());
    report_save("WAV", music_save_flash());
    report_save("RLV", video_save_flash());
    report_save("MP3", mp3_save_flash());
    putstr("Save pass complete. Check every line for failures.\n");
}

void persistence_restore_all(void)
{
    putstr("Restoring persistent data from QSPI Flash:\n");
    report_restore("Background", background_restore_flash());
    report_restore("MP3 tables", mp3_restore_tables_flash());
    report_restore("RAMFS", ramfs_load_flash());
    report_restore("TinyCC", tcc_loader_restore_flash());
    report_restore("WAV", music_restore_flash());
    report_restore("RLV", video_restore_flash());
    report_restore("MP3", mp3_restore_flash());
    putstr("Restore pass complete. Check every line for failures.\n");
}
