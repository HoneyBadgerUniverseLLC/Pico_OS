#include "core/filehash.h"
#include "core/legacy_text.h"
#include "core/workspace.h"
#include <stdlib.h>
#include "core/lfn.h"
#include "core/sha256.h"
#include "fat.h"
#include "sd.h"
#include "test_util.h"

#include <stdint.h>
#include <string.h>

#define FAKE_SECTOR_COUNT 6000
#define FAKE_SECTOR_MAX 67000
#define FAT_SIZE_SECTORS 24
#define ROOT_ENTRY_COUNT 512
#define ROOT_DIR_LBA (1 + 2 * FAT_SIZE_SECTORS)
#define SD_WRITE_HISTORY 512
#define UNDO_CAPACITY 8

typedef struct {
    uint32_t lba[UNDO_CAPACITY];
    uint8_t data[UNDO_CAPACITY][512];
    unsigned count;
} undo_log_t;

static uint8_t fake_disk_small[FAKE_SECTOR_COUNT][512];
static uint8_t fake_disk_large[FAKE_SECTOR_MAX][512];
static uint8_t (*fake_disk)[512] = fake_disk_small;
static uint8_t (*base_disk)[512] = fake_disk_small;
static uint32_t disk_sectors = FAKE_SECTOR_COUNT;
static sd_result_t fake_init_result = SD_OK;
static int64_t writes_left = -1;
static int32_t fake_read_error_lba = -1;
static uint32_t fake_write_attempts;
static uint32_t fake_writes_done;
static uint32_t fake_write_history[SD_WRITE_HISTORY];
static undo_log_t *recording;
static uint32_t sector_writes;

static bool remember_sector(undo_log_t *log, uint32_t lba) {
    if (!log || lba >= disk_sectors || log->count > UNDO_CAPACITY) return false;
    for (unsigned i = 0; i < log->count && i < UNDO_CAPACITY; i++)
        if (log->lba[i] == lba) return true;
    if (log->count >= UNDO_CAPACITY) return false;
    log->lba[log->count] = lba;
    memcpy(log->data[log->count], fake_disk[lba], 512);
    log->count++;
    return true;
}

static bool disk_write_raw(uint32_t lba, const uint8_t *data) {
    if (lba >= disk_sectors) return false;
    if (writes_left == 0) return false;
    if (writes_left > 0) writes_left--;
    memcpy(fake_disk[lba], data, 512);
    sector_writes++;
    return true;
}

static bool replay_undo(undo_log_t *log) {
    if (!log || log->count > UNDO_CAPACITY) return false;
    for (unsigned i = 0; i < log->count; i++) {
        if (log->lba[i] >= disk_sectors) return false;
        for (unsigned j = 0; j < i; j++)
            if (log->lba[j] == log->lba[i]) return false;
    }
    for (unsigned i = 0; i < log->count; i++)
        if (!disk_write_raw(log->lba[i], log->data[i])) return false;
    log->count = 0;
    return true;
}

sd_result_t sd_init(void) {
    return fake_init_result;
}

static bool card_offline;
void test_sd_offline(bool offline) {
    card_offline = offline;
}
sd_result_t sd_read_block(uint32_t lba, uint8_t *buf) {
    if (card_offline) return SD_ERROR;
    if (lba >= disk_sectors || (int32_t)lba == fake_read_error_lba) return SD_ERROR;
    memcpy(buf, fake_disk[lba], 512);
    return SD_OK;
}

sd_result_t sd_write_block(uint32_t lba, const uint8_t *buf) {
    if (lba >= disk_sectors) return SD_ERROR;
    fake_write_attempts++;
    if (writes_left == 0) return SD_ERROR;
    if (recording && !remember_sector(recording, lba)) return SD_ERROR;
    if (writes_left > 0) writes_left--;
    if (fake_writes_done < SD_WRITE_HISTORY) fake_write_history[fake_writes_done] = lba;
    fake_writes_done++;
    sector_writes++;
    memcpy(fake_disk[lba], buf, 512);
    return SD_OK;
}

void test_sd_reset_counters(void) {
    fake_write_attempts = 0;
    fake_writes_done = 0;
    sector_writes = 0;
    memset(fake_write_history, 0, sizeof fake_write_history);
}

void test_sd_budget(int64_t successful_writes) {
    writes_left = successful_writes;
}

uint32_t test_sd_writes_done(void) {
    return fake_writes_done;
}

uint32_t test_sd_write_attempts(void) {
    return fake_write_attempts;
}

bool test_sd_write_lba(uint32_t index, uint32_t *lba) {
    if (index >= fake_writes_done || index >= SD_WRITE_HISTORY || !lba) return false;
    *lba = fake_write_history[index];
    return true;
}

uint32_t test_sd_sectors(void) {
    return disk_sectors;
}

uint32_t test_sd_size_bytes(void) {
    return disk_sectors * 512u;
}

uint8_t *test_sd_resize(uint32_t sectors) {
    if (sectors == 0) return NULL;
    if (sectors <= FAKE_SECTOR_COUNT) {
        fake_disk = fake_disk_small;
    } else if (sectors <= FAKE_SECTOR_MAX) {
        fake_disk = fake_disk_large;
    } else {
        return NULL;
    }
    disk_sectors = sectors;
    fake_init_result = SD_OK;
    fake_read_error_lba = -1;
    writes_left = -1;
    test_sd_reset_counters();
    memset(fake_disk, 0, (size_t)disk_sectors * 512u);
    return (uint8_t *)fake_disk;
}

void test_sd_copy_out(uint8_t *dst) {
    memcpy(dst, fake_disk, (size_t)disk_sectors * 512u);
}

void test_sd_copy_in(const uint8_t *src) {
    memcpy(fake_disk, src, (size_t)disk_sectors * 512u);
}

uint8_t *test_sd_sector(uint32_t lba) {
    if (lba >= disk_sectors) return NULL;
    return (uint8_t *)fake_disk[lba];
}

static void set_u16(uint8_t *buf, size_t offset, uint16_t value) {
    buf[offset] = (uint8_t)value;
    buf[offset + 1] = (uint8_t)(value >> 8);
}

static void format_fake_fat16(void);

void test_sd_format(void) {
    fake_disk = fake_disk_small;
    disk_sectors = FAKE_SECTOR_COUNT;
    fake_init_result = SD_OK;
    fake_read_error_lba = -1;
    writes_left = -1;
    test_sd_reset_counters();
    format_fake_fat16();
}

void test_sd_fail_reads(bool enabled) {
    fake_read_error_lba = enabled ? ROOT_DIR_LBA : -1;
}

void test_sd_fail_writes(bool enabled) {
    writes_left = enabled ? 0 : -1;
}

static void format_fake_fat16(void) {
    memset(fake_disk, 0, (size_t)disk_sectors * 512u);
    uint8_t *boot = fake_disk[0];
    set_u16(boot, 11, 512);
    boot[13] = 1;
    set_u16(boot, 14, 1);
    boot[16] = 2;
    set_u16(boot, 17, ROOT_ENTRY_COUNT);
    set_u16(boot, 19, FAKE_SECTOR_COUNT);
    boot[21] = 0xF8;
    set_u16(boot, 22, FAT_SIZE_SECTORS);
    boot[510] = 0x55;
    boot[511] = 0xAA;
    set_u16(fake_disk[1], 0, 0xFFF8);
    set_u16(fake_disk[1], 2, 0xFFFF);
    set_u16(fake_disk[1 + FAT_SIZE_SECTORS], 0, 0xFFF8);
    set_u16(fake_disk[1 + FAT_SIZE_SECTORS], 2, 0xFFFF);
}

typedef struct {
    int count;
    char name[16];
    uint32_t size;
    bool is_dir;
} list_result_t;

static void capture_entry(const char *name, uint32_t size, bool is_dir, void *ctx) {
    list_result_t *result = ctx;
    result->count++;
    strncpy(result->name, name, sizeof result->name - 1);
    result->name[sizeof result->name - 1] = '\0';
    result->size = size;
    result->is_dir = is_dir;
}

typedef struct {
    int count;
    char short_name[16];
    char long_name[LFN_MAX_CHARS + 1];
    uint32_t size;
    bool is_dir;
} lfn_list_result_t;

static void capture_entry_ex(const char *short_name, const char *long_name, uint32_t size,
                             bool is_dir, void *ctx) {
    lfn_list_result_t *result = ctx;
    result->count++;
    strncpy(result->short_name, short_name, sizeof result->short_name - 1);
    result->short_name[sizeof result->short_name - 1] = '\0';
    if (long_name) {
        strncpy(result->long_name, long_name, sizeof result->long_name - 1);
        result->long_name[sizeof result->long_name - 1] = '\0';
    } else {
        result->long_name[0] = '\0';
    }
    result->size = size;
    result->is_dir = is_dir;
}

static bool stop_scan(uint32_t sector, uint32_t count, void *ctx) {
    (void)ctx;
    CHECK(sector < count);
    return sector < 2;
}

/* FAT32 needs at least 65525 clusters. Keep its larger image out of the
   usual FAT16 setup and out of firmware entirely. */
enum { F32_RESERVED = 32, F32_FAT = 512, F32_SECTORS = F32_RESERVED + 2 * F32_FAT + 65526 };

static void format_fake_fat32(void) {
    memset(fake_disk, 0, F32_SECTORS * 512u);
    uint8_t *boot = fake_disk[0];
    set_u16(boot, 11, 512);
    boot[13] = 1;
    set_u16(boot, 14, F32_RESERVED);
    boot[16] = 2;
    boot[21] = 0xF8;
    set_u16(boot, 32, F32_SECTORS & 0xffff);
    set_u16(boot, 34, F32_SECTORS >> 16);
    set_u16(boot, 36, F32_FAT);
    set_u16(boot, 44, 2);
    set_u16(boot, 48, 0xffff);
    set_u16(boot, 510, 0xaa55);
    for (unsigned i = 0; i < 2; i++) {
        uint8_t *fat = fake_disk[F32_RESERVED + i * F32_FAT];
        memset(fat, 0xff, 12);
        fat[0] = 0xf8;
        fat[3] = fat[7] = fat[11] = 0x0f;
    }
}

static void test_undo_bounds(void) {
    undo_log_t log = {0};
    uint8_t buf[512] = {0};
    format_fake_fat16();
    for (unsigned i = 0; i < UNDO_CAPACITY; i++)
        CHECK(remember_sector(&log, i));
    CHECK(remember_sector(&log, 1));
    recording = &log;
    buf[0] = 1;
    CHECK_EQ(sd_write_block(UNDO_CAPACITY, buf), SD_ERROR);
    CHECK_EQ(fake_disk[UNDO_CAPACITY][0], 0);
    recording = NULL;
    CHECK(!remember_sector(&log, disk_sectors));
    log.count++;
    CHECK(!remember_sector(&log, 0));
    CHECK(!replay_undo(&log));
    log.count--;
    log.lba[0] = disk_sectors;
    sector_writes = 0;
    CHECK(!replay_undo(&log));
    log.lba[0] = 1;
    CHECK(!replay_undo(&log));
    CHECK_EQ(sector_writes, 0);
}

static void test_replacement_cuts(bool wide) {
    uint8_t before[513], after[1025], received[1025];
    memset(before, 0x57, sizeof before);
    memset(after, 0xa2, sizeof after);
    const char *path = "/Interrupted document.txt";
    if (wide) {
        uint8_t (*image)[512] = calloc(F32_SECTORS, 512);
        CHECK(image != NULL);
        if (!image) return;
        fake_disk = image;
        disk_sectors = F32_SECTORS;
    }
    unsigned end = 0, mismatches = 0;
    for (int limit = -1; limit <= (int)end; limit++) {
        if (wide) format_fake_fat32();
        else
            format_fake_fat16();
        CHECK_EQ(fat_mount(), FAT_OK);
        CHECK_EQ(fat_create(path, before, sizeof before), FAT_OK);
        fat_usage_t baseline = {0};
        CHECK_EQ(fat_get_usage(&baseline), FAT_OK);
        sector_writes = 0;
        undo_log_t log = {0};
        recording = &log;
        writes_left = limit;
        fat_result_t rc = fat_write_atomic(path, after, sizeof after);
        writes_left = -1;
        recording = NULL;
        if (limit == -1) {
            CHECK_EQ(rc, FAT_OK);
            end = sector_writes;
            CHECK(end > 0 && end < 128);
            if (end >= 128) break;
        }
        const unsigned start = wide ? F32_RESERVED : 1;
        const unsigned span = wide ? F32_FAT : FAT_SIZE_SECTORS;
        if (memcmp(fake_disk[start], fake_disk[start + span], span * 512u)) mismatches++;
        /* First check the real driver without relying on the prototype:
           publication may precede old-chain reclamation. */
        CHECK_EQ(fat_mount(), FAT_OK);
        fat_file_t visible = {0};
        CHECK_EQ(fat_open(path, &visible), FAT_OK);
        const uint32_t visible_size = rc == FAT_OK ? sizeof after : sizeof before;
        CHECK_EQ(visible.size, visible_size);
        CHECK_EQ(fat_read(&visible, received, sizeof received), visible_size);
        CHECK(memcmp(received, rc == FAT_OK ? after : before, visible_size) == 0);
        const bool complete = limit < 0 || limit == (int)end;
        if (complete) {
            CHECK_EQ(rc, FAT_OK);
            log.count = 0; /* Model a durable commit after the last media write. */
        } else if (log.count) {
            /* Interrupt rollback itself, then retry from the same before-images. */
            writes_left = (int32_t)log.count / 2;
            CHECK(!replay_undo(&log));
            writes_left = -1;
        }
        for (unsigned pass = 0; pass < 2; pass++) {
            CHECK(replay_undo(&log));
            CHECK_EQ(log.count, 0);
            CHECK_EQ(fat_mount(), FAT_OK);
            fat_file_t file = {0};
            CHECK_EQ(fat_open(path, &file), FAT_OK);
            const uint32_t size = complete ? sizeof after : sizeof before;
            CHECK_EQ(file.size, size);
            CHECK_EQ(fat_read(&file, received, sizeof received), size);
            CHECK(memcmp(received, complete ? after : before, size) == 0);
            fat_usage_t usage = {0};
            CHECK_EQ(fat_get_usage(&usage), FAT_OK);
            CHECK_EQ(usage.free_bytes, baseline.free_bytes - (complete ? 512u : 0u));
            CHECK(memcmp(fake_disk[start], fake_disk[start + span], span * 512u) == 0);
        }
    }
    printf("FAT%u: %u writes, %u mirrored FAT discrepancies before recovery\n", wide ? 32 : 16, end,
           mismatches);
    if (wide) {
        free(fake_disk);
        fake_disk = base_disk;
        disk_sectors = FAKE_SECTOR_COUNT;
    }
}

void test_fat(void) {
    uint8_t contents[900];
    const uint8_t extra[] = {0xA1, 0xB2, 0xC3, 0xD4};
    uint8_t received[sizeof contents + sizeof extra];
    for (size_t i = 0; i < sizeof contents; i++)
        contents[i] = (uint8_t)(i * 13);

    fat_file_t file;
    CHECK_EQ(fat_open("/MISSING.TXT", &file), FAT_ERR_NOTMOUNTED);

    fake_init_result = SD_NOCARD;
    CHECK_EQ(fat_mount(), FAT_ERR_IO);
    fake_init_result = SD_OK;
    test_undo_bounds();
    test_replacement_cuts(false);
    test_replacement_cuts(true);
    /* MBR partition table must survive the boot sector read. */
    format_fake_fat16();
    memmove(fake_disk[32], fake_disk[0], (FAKE_SECTOR_COUNT - 32) * 512u);
    memset(fake_disk[0], 0, 512);
    fake_disk[0][450] = 0x06;
    fake_disk[0][454] = 32;
    set_u16(fake_disk[0], 458, FAKE_SECTOR_COUNT - 32);
    set_u16(fake_disk[32], 19, FAKE_SECTOR_COUNT - 32);
    fake_disk[0][510] = 0x55;
    fake_disk[0][511] = 0xAA;
    memcpy(fake_disk[32 + ROOT_DIR_LBA], "PART    TXT", 11);
    list_result_t partition_listing = {0};
    CHECK_EQ(fat_mount(), FAT_OK);
    CHECK_EQ(fat_ls("/", capture_entry, &partition_listing), FAT_OK);
    CHECK_EQ(partition_listing.count, 1);
    CHECK_STR_EQ(partition_listing.name, "PART.TXT");

    format_fake_fat16();
    CHECK_EQ(fat_mount(), FAT_OK);
    fat_usage_t usage;
    fake_read_error_lba = 1;
    CHECK_EQ(fat_geometry(&usage), FAT_OK);
    uint64_t capacity = usage.total_bytes;
    CHECK(capacity > 0);
    CHECK_EQ(fat_get_usage(&usage), FAT_ERR_IO);
    fake_read_error_lba = -1;
    CHECK_EQ(fat_scan_usage(&usage, stop_scan, NULL), FAT_ERR_CANCELLED);
    CHECK_EQ(usage.total_bytes, capacity);
    CHECK_EQ(usage.free_bytes, 0);
    CHECK_EQ(fat_get_usage(&usage), FAT_OK);
    CHECK_EQ(usage.used_bytes + usage.free_bytes, capacity);

    /* A reset after an interrupted checkpoint must leave a complete
       recoverable draft and the independently saved original. */
    size_t bytes = sizeof(checkpoint_t) + 8192;
    checkpoint_t *draft = calloc(1, bytes);
    CHECK(draft != NULL);
    if (!draft) return;
    for (int limit = 0; limit <= 100; limit += 5) {
        format_fake_fat16();
        CHECK_EQ(fat_mount(), FAT_OK);
        CHECK_EQ(fat_create("/ORIG.TXT", contents, sizeof contents), FAT_OK);
        memcpy(draft->magic, "PICOED1", 8);
        strcpy(draft->path, "/ORIG.TXT");
        draft->dirty = 1;
        draft->pos = 8192;
        memset(draft->text, 'a', 8192);
        checkpoint_hash(draft, bytes, draft->digest);
        CHECK_EQ(fat_write_atomic("/HBEDIT.SES", (uint8_t *)draft, (uint32_t)bytes), FAT_OK);
        draft->pos = 4096;
        memset(draft->text, 'b', 8192);
        checkpoint_hash(draft, bytes, draft->digest);
        writes_left = limit;
        fat_result_t rc = fat_write_atomic("/HBEDIT.SES", (uint8_t *)draft, (uint32_t)bytes);
        writes_left = -1;
        memset(draft, 0, bytes);
        CHECK_EQ(fat_mount(), FAT_OK);
        CHECK_EQ(fat_open("/HBEDIT.SES", &file), FAT_OK);
        CHECK_EQ(file.size, bytes);
        CHECK_EQ(fat_read(&file, draft, (uint32_t)bytes), (int32_t)bytes);
        CHECK(checkpoint_valid(draft, bytes, 8192));
        CHECK_EQ(draft->pos, rc == FAT_OK ? 4096 : 8192);
        CHECK_EQ(draft->text[8191], rc == FAT_OK ? 'b' : 'a');
        CHECK_EQ(fat_open("/ORIG.TXT", &file), FAT_OK);
        CHECK_EQ(fat_read(&file, received, sizeof contents), sizeof contents);
        CHECK(memcmp(received, contents, sizeof contents) == 0);
    }
    free(draft);

    /* Cut power at successive sector boundaries, including publication and
       reclamation. The visible long-name file must be entirely old or new. */
    int failures = 0, successes = 0;
    for (int limit = 0; limit < 16; limit++) {
        format_fake_fat16();
        CHECK_EQ(fat_mount(), FAT_OK);
        CHECK_EQ(fat_create("/_ATOMIC.TMP", extra, sizeof extra), FAT_OK);
        CHECK_EQ(fat_create("/Document file.txt", extra, sizeof extra), FAT_OK);
        writes_left = limit;
        fat_result_t result = fat_write_atomic("/Document file.txt", contents, sizeof contents);
        writes_left = -1;
        CHECK_EQ(fat_mount(), FAT_OK);
        CHECK_EQ(fat_open("/Document file.txt", &file), FAT_OK);
        if (result == FAT_OK) {
            successes++;
            CHECK_EQ(file.size, sizeof contents);
            CHECK_EQ(fat_read(&file, received, sizeof contents), sizeof contents);
            CHECK(memcmp(received, contents, sizeof contents) == 0);
        } else {
            failures++;
            CHECK_EQ(file.size, sizeof extra);
            CHECK_EQ(fat_read(&file, received, sizeof extra), sizeof extra);
            CHECK(memcmp(received, extra, sizeof extra) == 0);
        }
        CHECK_EQ(fat_open("/_ATOMIC.TMP", &file), FAT_OK);
        CHECK_EQ(fat_read(&file, received, sizeof extra), sizeof extra);
        CHECK(memcmp(received, extra, sizeof extra) == 0);
    }
    CHECK(failures > 0 && successes > 0);
    CHECK_EQ(fat_write_atomic("/Document file.txt", NULL, 0), FAT_OK);
    CHECK_EQ(fat_open("/Document file.txt", &file), FAT_OK);
    CHECK_EQ(file.size, 0);

    format_fake_fat16();
    CHECK_EQ(fat_mount(), FAT_OK);
    CHECK_EQ(fat_is_dir("/"), FAT_OK);

    list_result_t listing = {0};
    CHECK_EQ(fat_ls("/", capture_entry, &listing), FAT_OK);
    CHECK_EQ(listing.count, 0);

    CHECK_EQ(fat_create("/HELLO.TXT", contents, sizeof contents), FAT_OK);
    CHECK_EQ(fat_create("/HELLO.TXT", contents, sizeof contents), FAT_ERR_EXISTS);
    CHECK_EQ(fat_open("/HELLO.TXT", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof contents);
    CHECK_EQ(fat_read(&file, received, 512), 512);
    CHECK_EQ(fat_read(&file, received + 512, sizeof contents - 512), sizeof contents - 512);
    CHECK(memcmp(contents, received, sizeof contents) == 0);
    CHECK_EQ(fat_read(&file, received, 1), FAT_ERR_EOF);

    CHECK_EQ(fat_append("/HELLO.TXT", extra, sizeof extra), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.TXT", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof received);
    CHECK_EQ(fat_read(&file, received, sizeof received), sizeof received);
    CHECK(memcmp(contents, received, sizeof contents) == 0);
    CHECK(memcmp(extra, received + sizeof contents, sizeof extra) == 0);

    const uint8_t replacement[] = {'n', 'e', 'w'};
    CHECK_EQ(fat_write_atomic("/HELLO.TXT", replacement, sizeof replacement), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.TXT", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof replacement);
    CHECK_EQ(fat_read(&file, received, sizeof received), sizeof replacement);
    CHECK(memcmp(replacement, received, sizeof replacement) == 0);

    /* A 4-character extension does not fit 8.3, so it must be written as a
       VFAT long name plus an 8.3 alias. This is the on-device .mapp path. */
    uint8_t app[340];
    for (size_t i = 0; i < sizeof app; i++)
        app[i] = (uint8_t)(i * 31 + 7);
    CHECK_EQ(fat_create("/HELLO.MAPP", app, sizeof app), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.MAPP", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof app);
    CHECK_EQ(fat_read(&file, received, sizeof app), sizeof app);
    CHECK(memcmp(app, received, sizeof app) == 0);
    /* The auto-generated 8.3 alias resolves too. */
    CHECK_EQ(fat_open("/HELLO~1.MAP", &file), FAT_OK);

    lfn_list_result_t lex = {0};
    CHECK_EQ(fat_ls_ex("/", capture_entry_ex, &lex), FAT_OK);
    CHECK_EQ(lex.count, 2);
    CHECK_STR_EQ(lex.long_name, "HELLO.MAPP");

    /* Atomic write with binary .mapp content (the original reported bug). */
    uint8_t app2[400];
    for (size_t i = 0; i < sizeof app2; i++)
        app2[i] = (uint8_t)(i * 17 + 3);
    CHECK_EQ(fat_write_atomic("/HELLO.MAPP", app2, sizeof app2), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.MAPP", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof app2);
    CHECK_EQ(fat_read(&file, received, sizeof app2), sizeof app2);
    CHECK(memcmp(app2, received, sizeof app2) == 0);

    /* Append (YMODEM write path) to a long-name file. */
    const uint8_t tail[] = {0xA1, 0xB2, 0xC3, 0xD4};
    CHECK_EQ(fat_append("/HELLO.MAPP", tail, sizeof tail), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.MAPP", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof app2 + sizeof tail);

    /* Rename a long-name file to another long name. */
    CHECK_EQ(fat_rename("/HELLO.MAPP", "/RENAMED.MAPP"), FAT_OK);
    CHECK_EQ(fat_open("/HELLO.MAPP", &file), FAT_ERR_NOTFOUND);
    CHECK_EQ(fat_open("/RENAMED.MAPP", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof app2 + sizeof tail);

    /* A name longer than 12 characters exercises multiple LFN slots. */
    CHECK_EQ(fat_create("/ABI_LAYOUT_PROBE.MAPP", app, sizeof app), FAT_OK);
    CHECK_EQ(fat_open("/ABI_LAYOUT_PROBE.MAPP", &file), FAT_OK);
    CHECK_EQ(file.size, sizeof app);

    /* Unlink must also remove the LFN slots, leaving no orphaned entries. */
    CHECK_EQ(fat_unlink("/RENAMED.MAPP"), FAT_OK);
    CHECK_EQ(fat_unlink("/ABI_LAYOUT_PROBE.MAPP"), FAT_OK);
    listing = (list_result_t){0};
    CHECK_EQ(fat_ls("/", capture_entry, &listing), FAT_OK);
    CHECK_EQ(listing.count, 1); /* only HELLO.TXT remains */
    CHECK_EQ(fat_open("/RENAMED.MAPP", &file), FAT_ERR_NOTFOUND);
    CHECK_EQ(fat_open("/ABI_LAYOUT_PROBE.MAPP", &file), FAT_ERR_NOTFOUND);

    listing = (list_result_t){0};
    CHECK_EQ(fat_ls("/", capture_entry, &listing), FAT_OK);
    CHECK_EQ(listing.count, 1);
    CHECK_STR_EQ(listing.name, "HELLO.TXT");
    CHECK_EQ(listing.size, sizeof replacement);
    CHECK(!listing.is_dir);
    CHECK_EQ(fat_is_dir("/HELLO.TXT"), FAT_ERR_NOTFILE);
    CHECK_EQ(fat_open("/MISSING.TXT", &file), FAT_ERR_NOTFOUND);

    CHECK_EQ(fat_mkdir("/DOCS"), FAT_OK);
    CHECK_EQ(fat_mkdir("/DOCS"), FAT_ERR_EXISTS);
    CHECK_EQ(fat_is_dir("/DOCS"), FAT_OK);
    CHECK_EQ(fat_create("/DOCS/NOTE.TXT", contents, 12), FAT_OK);
    CHECK_EQ(fat_unlink("/DOCS"), FAT_ERR_NOTEMPTY);
    CHECK_EQ(fat_rename("/DOCS/NOTE.TXT", "/DOCS/RENAMED.TXT"), FAT_OK);
    CHECK_EQ(fat_open("/DOCS/RENAMED.TXT", &file), FAT_OK);

    CHECK_EQ(fat_mkdir("/OTHER"), FAT_OK);
    CHECK_EQ(fat_rename("/DOCS/RENAMED.TXT", "/OTHER/RENAMED.TXT"), FAT_ERR_UNSUPPORTED);
    CHECK_EQ(fat_unlink("/DOCS/RENAMED.TXT"), FAT_OK);
    CHECK_EQ(fat_unlink("/DOCS"), FAT_OK);

    /* Hashing a file on the card. "mpkg verify" digests what is installed, so
       end-of-file has to be a normal exit and the byte count must match. */
    uint8_t big[4096];
    for (size_t i = 0; i < sizeof big; i++)
        big[i] = (uint8_t)(i * 7u + 3u);
    CHECK_EQ(fat_create("/BIG.BIN", big, sizeof big), FAT_OK);
    CHECK_EQ(fat_create("/ODD.BIN", big, 1000), FAT_OK);

    uint8_t expected[SHA256_DIGEST_SIZE];
    uint8_t digest[SHA256_DIGEST_SIZE];
    uint32_t hashed = 0;
    sha256_ctx_t ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, big, sizeof big);
    sha256_final(&ctx, expected);

    CHECK_EQ(fat_open("/BIG.BIN", &file), FAT_OK);
    CHECK(filehash_fat_file(&file, digest, &hashed));
    CHECK_EQ(hashed, sizeof big);
    CHECK(memcmp(digest, expected, sizeof digest) == 0);
    /* A file that is an exact multiple of the read chunk must not be
       reported as a failure when the next read hits end-of-file. */
    CHECK_EQ(fat_read(&file, received, 1), FAT_ERR_EOF);

    /* Two digests of the same file agree; a different length does not. */
    sha256_ctx_t short_ctx;
    sha256_init(&short_ctx);
    sha256_update(&short_ctx, big, 1000);
    sha256_final(&short_ctx, expected);
    CHECK_EQ(fat_open("/ODD.BIN", &file), FAT_OK);
    CHECK(filehash_fat_file(&file, digest, &hashed));
    CHECK_EQ(hashed, 1000);
    CHECK(memcmp(digest, expected, sizeof digest) == 0);

    /* The size is optional, and a null file is rejected. */
    CHECK_EQ(fat_open("/BIG.BIN", &file), FAT_OK);
    CHECK(filehash_fat_file(&file, digest, NULL));
    CHECK(!filehash_fat_file(NULL, digest, &hashed));
    CHECK(!filehash_fat_file(&file, NULL, &hashed));

    CHECK_EQ(fat_unlink("/BIG.BIN"), FAT_OK);
    CHECK_EQ(fat_unlink("/ODD.BIN"), FAT_OK);

    /* The same bounded reader is used by all five legacy organizers. */
    char text[16];
    CHECK_EQ(legacy_text_read("/MISSING.TXT", text, sizeof text), 0);
    CHECK_STR_EQ(text, "");
    CHECK_EQ(fat_create("/EMPTY.TXT", (const uint8_t *)"", 0), FAT_OK);
    CHECK_EQ(legacy_text_read("/EMPTY.TXT", text, sizeof text), 0);
    CHECK_EQ(fat_create("/TODO.TXT", (const uint8_t *)"[ ] task", 8), FAT_OK);
    CHECK_EQ(legacy_text_read("/TODO.TXT", text, sizeof text), 8);
    CHECK_STR_EQ(text, "[ ] task");
    CHECK_EQ(legacy_text_read("/TODO.TXT", text, 9), 8);
    CHECK_EQ(legacy_text_read("/TODO.TXT", text, 8), LEGACY_TEXT_TOO_LARGE);
    CHECK_EQ(legacy_text_read("/TODO.TXT", text, 0), LEGACY_TEXT_ERROR);
    CHECK_EQ(fat_create("/BAD.TXT", (const uint8_t *)"a\0b", 3), FAT_OK);
    CHECK_EQ(legacy_text_read("/BAD.TXT", text, sizeof text), LEGACY_TEXT_BINARY);
    CHECK_EQ(legacy_text_read("/OTHER", text, sizeof text), LEGACY_TEXT_ERROR);
    fake_read_error_lba = ROOT_DIR_LBA;
    CHECK_EQ(legacy_text_read("/TODO.TXT", text, sizeof text), LEGACY_TEXT_ERROR);
    fake_read_error_lba = -1;
    CHECK_EQ(legacy_text_read("/TODO.TXT", text, sizeof text), 8);
    CHECK_STR_EQ(text, "[ ] task");

    fake_read_error_lba = ROOT_DIR_LBA;
    CHECK_EQ(fat_ls("/", capture_entry, &listing), FAT_ERR_IO);
    fake_read_error_lba = -1;
}
