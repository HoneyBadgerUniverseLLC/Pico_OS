/*
 * test_volume.c — SD/RAM volume status, path schemes and cross-volume copy.
 */

#include "core/volume.h"
#include "fat.h"
#include "ramdisk.h"
#include "test_sd.h"
#include "test_util.h"

#include <stdlib.h>
#include <string.h>

static const uint8_t payload[] = "Satchel/OS volume copy test payload.";

static void reset_volumes(void) {
    test_sd_format();
    CHECK_EQ(fat_mount(), FAT_OK);
    CHECK(ramdisk_init());
    (void)ramdisk_remove("VOLA");
    (void)ramdisk_remove("VOLB");
    (void)ramdisk_remove("VOLC");
    (void)ramdisk_remove("VOLBIG");
    (void)ramdisk_remove("VOLXL");
    (void)ramdisk_remove("VOLEM");
}

static void read_sd_file(const char *path, uint8_t *buf, size_t cap, size_t *len) {
    fat_file_t file;
    *len = 0;
    if (fat_open(path, &file) != FAT_OK) return;
    int32_t got = fat_read(&file, buf, (uint32_t)cap);
    if (got > 0) *len = (size_t)got;
}

static void test_volume_query(void) {
    reset_volumes();

    volume_info_t info;
    CHECK_EQ(volume_query(VOLUME_SD, &info), VOLUME_OK);
    CHECK(info.mounted);
    CHECK(info.writable);
    CHECK(!info.usage_known);
    CHECK(info.capacity_bytes > 0);
    CHECK_STR_EQ(info.name, "SD");
    CHECK_EQ(info.error, VOLUME_OK);

    CHECK_EQ(volume_query(VOLUME_RAM, &info), VOLUME_OK);
    CHECK(info.mounted);
    CHECK(info.writable);
    CHECK(info.usage_known);
    CHECK(info.capacity_bytes > 0);
    CHECK(info.used_bytes <= info.capacity_bytes);
    CHECK_EQ(info.free_bytes, info.capacity_bytes - info.used_bytes);
    CHECK_STR_EQ(info.name, "RAM");

    CHECK_EQ(volume_query(VOLUME_COUNT, &info), VOLUME_ERR_INVALID);
    CHECK_EQ(volume_query(VOLUME_SD, NULL), VOLUME_ERR_INVALID);

    CHECK_STR_EQ(volume_name(VOLUME_SD), "SD");
    CHECK_STR_EQ(volume_name(VOLUME_RAM), "RAM");
    CHECK_STR_EQ(volume_result_str(VOLUME_OK), "OK");
    CHECK(volume_result_str(VOLUME_ERR_NO_SPACE)[0] != '\0');
}

static void test_volume_parse_path(void) {
    volume_id_t volume = VOLUME_COUNT;
    const char *rest = NULL;

    CHECK(volume_parse_path("ram:NOTES.TXT", &volume, &rest));
    CHECK_EQ(volume, VOLUME_RAM);
    CHECK_STR_EQ(rest, "NOTES.TXT");

    CHECK(volume_parse_path("RAM:UPPER.TXT", &volume, &rest));
    CHECK_EQ(volume, VOLUME_RAM);
    CHECK_STR_EQ(rest, "UPPER.TXT");

    CHECK(volume_parse_path("sd:/NOTES.TXT", &volume, &rest));
    CHECK_EQ(volume, VOLUME_SD);
    CHECK_STR_EQ(rest, "/NOTES.TXT");

    CHECK(!volume_parse_path("/NOTES.TXT", &volume, &rest));
    CHECK_EQ(volume, VOLUME_SD);
    CHECK_STR_EQ(rest, "/NOTES.TXT");

    CHECK(!volume_parse_path("ramdisk", &volume, &rest));
    CHECK_EQ(volume, VOLUME_SD);
    CHECK_STR_EQ(rest, "ramdisk");
}

static void test_copy_between_volumes(void) {
    reset_volumes();
    CHECK_EQ(fat_create("/VOLA.TXT", payload, sizeof payload), FAT_OK);

    /* SD -> RAM */
    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLA.TXT", VOLUME_RAM, "VOLA", NULL), VOLUME_OK);
    uint32_t length = 0;
    const uint8_t *ram = ramdisk_get("VOLA", &length);
    CHECK(ram != NULL);
    CHECK_EQ(length, sizeof payload);
    CHECK(ram && memcmp(ram, payload, sizeof payload) == 0);

    /* RAM -> SD */
    CHECK_EQ(volume_copy_file(VOLUME_RAM, "VOLA", VOLUME_SD, "/VOLB.TXT", NULL), VOLUME_OK);
    uint8_t buf[64];
    size_t got = 0;
    read_sd_file("/VOLB.TXT", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof payload);
    CHECK(memcmp(buf, payload, sizeof payload) == 0);

    /* RAM -> RAM */
    CHECK_EQ(volume_copy_file(VOLUME_RAM, "VOLA", VOLUME_RAM, "VOLB", NULL), VOLUME_OK);
    ram = ramdisk_get("VOLB", &length);
    CHECK(ram != NULL);
    CHECK_EQ(length, sizeof payload);
    CHECK(ram && memcmp(ram, payload, sizeof payload) == 0);

    /* SD -> SD */
    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLA.TXT", VOLUME_SD, "/VOLC.TXT", NULL), VOLUME_OK);
    read_sd_file("/VOLC.TXT", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof payload);
    CHECK(memcmp(buf, payload, sizeof payload) == 0);

    /* Destinations are never replaced implicitly. */
    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLA.TXT", VOLUME_SD, "/VOLB.TXT", NULL),
             VOLUME_ERR_EXISTS);
    CHECK_EQ(volume_copy_file(VOLUME_RAM, "VOLA", VOLUME_RAM, "VOLB", NULL), VOLUME_ERR_EXISTS);
}

static void test_copy_errors(void) {
    reset_volumes();
    CHECK_EQ(fat_create("/VOLA.TXT", payload, sizeof payload), FAT_OK);

    CHECK_EQ(volume_copy_file(VOLUME_SD, "/MISSING.TXT", VOLUME_RAM, "VOLA", NULL),
             VOLUME_ERR_NOT_FOUND);
    CHECK_EQ(volume_copy_file(VOLUME_RAM, "MISSING", VOLUME_SD, "/VOLB.TXT", NULL),
             VOLUME_ERR_NOT_FOUND);

    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLA.TXT", VOLUME_RAM, "bad/name", NULL),
             VOLUME_ERR_INVALID);
    CHECK_EQ(volume_copy_file(VOLUME_RAM, "bad/name", VOLUME_SD, "/VOLB.TXT", NULL),
             VOLUME_ERR_INVALID);
    CHECK_EQ(volume_copy_file(VOLUME_SD, "", VOLUME_RAM, "VOLA", NULL), VOLUME_ERR_INVALID);
    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLA.TXT", VOLUME_RAM, "", NULL), VOLUME_ERR_INVALID);
    CHECK_EQ(volume_copy_file(VOLUME_COUNT, "/VOLA.TXT", VOLUME_RAM, "VOLA", NULL),
             VOLUME_ERR_INVALID);
    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLA.TXT", VOLUME_SD, "/VOLA.TXT", NULL),
             VOLUME_ERR_INVALID);
    CHECK_EQ(volume_copy_file(VOLUME_RAM, "VOLA", VOLUME_RAM, "VOLA", NULL), VOLUME_ERR_INVALID);

    /* A refused card write leaves no partial destination. */
    test_sd_fail_writes(true);
    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLA.TXT", VOLUME_RAM, "VOLB", NULL), VOLUME_OK);
    volume_result_t failed = volume_copy_file(VOLUME_RAM, "VOLB", VOLUME_SD, "/VOLB.TXT", NULL);
    CHECK(failed == VOLUME_ERR_IO || failed == VOLUME_ERR_NO_SPACE);
    test_sd_fail_writes(false);
    fat_file_t file;
    CHECK(fat_open("/VOLB.TXT", &file) != FAT_OK);

    /* A failed card read is reported and leaves no RAM destination. */
    test_sd_fail_reads(true);
    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLA.TXT", VOLUME_RAM, "VOLC", NULL), VOLUME_ERR_IO);
    test_sd_fail_reads(false);
    uint32_t length = 0;
    CHECK(ramdisk_get("VOLC", &length) == NULL);
}

static bool cancel_now(void *ctx) {
    int *allowed = (int *)ctx;
    if (*allowed <= 0) return true;
    (*allowed)--;
    return false;
}

static void test_copy_cancel(void) {
    reset_volumes();

    uint8_t cancel_data[1500];
    for (size_t i = 0; i < sizeof cancel_data; i++)
        cancel_data[i] = (uint8_t)(i & 0xFF);
    CHECK_EQ(fat_create("/VOLXL.TXT", cancel_data, sizeof cancel_data), FAT_OK);
    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLXL.TXT", VOLUME_RAM, "VOLXL", NULL), VOLUME_OK);

    volume_copy_opts_t opts = {.cancelled = cancel_now, .cancelled_ctx = NULL};
    int allowed = 1;
    opts.cancelled_ctx = &allowed;
    CHECK_EQ(volume_copy_file(VOLUME_RAM, "VOLXL", VOLUME_SD, "/VOLXL2.TXT", &opts),
             VOLUME_ERR_CANCELLED);

    fat_file_t file;
    CHECK(fat_open("/VOLXL2.TXT", &file) != FAT_OK);

    /* A cancelled RAM destination is not created either. */
    allowed = 1;
    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLXL.TXT", VOLUME_RAM, "VOLC", &opts),
             VOLUME_ERR_CANCELLED);
    uint32_t length = 0;
    CHECK(ramdisk_get("VOLC", &length) == NULL);
}

static void test_copy_no_space(void) {
    reset_volumes();

    uint32_t big_len = ramdisk_capacity() + 1;
    uint8_t *big = (uint8_t *)malloc(big_len);
    CHECK(big != NULL);
    if (!big) return;
    for (uint32_t i = 0; i < big_len; i++)
        big[i] = (uint8_t)(i * 7u);
    CHECK_EQ(fat_create("/VOLBIG.BIN", big, big_len), FAT_OK);
    free(big);

    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLBIG.BIN", VOLUME_RAM, "VOLBIG", NULL),
             VOLUME_ERR_NO_SPACE);
    uint32_t length = 0;
    CHECK(ramdisk_get("VOLBIG", &length) == NULL);
}

static void test_copy_empty(void) {
    reset_volumes();

    const uint8_t empty = 0;
    CHECK_EQ(fat_create("/VOLEM.TXT", &empty, 0), FAT_OK);
    CHECK_EQ(volume_copy_file(VOLUME_SD, "/VOLEM.TXT", VOLUME_RAM, "VOLEM", NULL), VOLUME_OK);
    uint32_t length = 1;
    CHECK(ramdisk_get("VOLEM", &length) != NULL);
    CHECK_EQ(length, 0);

    CHECK_EQ(volume_copy_file(VOLUME_RAM, "VOLEM", VOLUME_SD, "/VOLEM2.TXT", NULL), VOLUME_OK);
    fat_file_t file;
    CHECK_EQ(fat_open("/VOLEM2.TXT", &file), FAT_OK);
    CHECK_EQ(file.size, 0);
}

static void test_copy_tree(void) {
    reset_volumes();
    CHECK_EQ(fat_mkdir("/SRC"), FAT_OK);
    CHECK_EQ(fat_mkdir("/SRC/Sub"), FAT_OK);
    CHECK_EQ(fat_create("/SRC/A.TXT", payload, sizeof payload), FAT_OK);
    CHECK_EQ(fat_create("/SRC/Sub/B.TXT", payload, sizeof payload), FAT_OK);
    CHECK_EQ(fat_mkdir("/SRC/Long Folder Name"), FAT_OK);
    CHECK_EQ(fat_create("/SRC/Long Folder Name/long file name.txt", payload, sizeof payload),
             FAT_OK);

    CHECK_EQ(volume_copy_tree(VOLUME_SD, "/SRC", VOLUME_SD, "/DST", NULL), VOLUME_OK);
    uint8_t buf[64];
    size_t got = 0;
    read_sd_file("/DST/A.TXT", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof payload);
    CHECK(memcmp(buf, payload, sizeof payload) == 0);
    read_sd_file("/DST/Sub/B.TXT", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof payload);
    CHECK(memcmp(buf, payload, sizeof payload) == 0);
    read_sd_file("/DST/Long Folder Name/long file name.txt", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof payload);
    CHECK(memcmp(buf, payload, sizeof payload) == 0);

    CHECK_EQ(volume_copy_tree(VOLUME_SD, "/SRC", VOLUME_SD, "/DST", NULL), VOLUME_ERR_EXISTS);
    CHECK_EQ(volume_copy_tree(VOLUME_SD, "/SRC", VOLUME_SD, "/SRC", NULL), VOLUME_ERR_INVALID);
    CHECK_EQ(volume_copy_tree(VOLUME_SD, "/SRC", VOLUME_SD, "/SRC/COPY", NULL), VOLUME_ERR_INVALID);
    CHECK_EQ(volume_copy_tree(VOLUME_SD, "/MISSING", VOLUME_SD, "/NOPE", NULL),
             VOLUME_ERR_NOT_FOUND);
    CHECK_EQ(volume_copy_tree(VOLUME_SD, "/SRC", VOLUME_SD, "", NULL), VOLUME_ERR_INVALID);
    CHECK_EQ(volume_copy_tree(VOLUME_RAM, "VOLA", VOLUME_SD, "/NOPE", NULL),
             VOLUME_ERR_UNSUPPORTED);

    /* Cancellation removes the partial destination and leaves the source. */
    int allowed = 1;
    volume_copy_opts_t opts = {.cancelled = cancel_now, .cancelled_ctx = &allowed};
    CHECK_EQ(volume_copy_tree(VOLUME_SD, "/SRC", VOLUME_SD, "/DSTC", &opts), VOLUME_ERR_CANCELLED);
    fat_file_t probe;
    CHECK(fat_open("/DSTC", &probe) != FAT_OK);
    CHECK(fat_is_dir("/DSTC") != FAT_OK);
    read_sd_file("/SRC/A.TXT", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof payload);
}

static void test_integrity_check(void) {
    reset_volumes();
    (void)ramdisk_remove("RCHECK");
    volume_check_stats_t stats = {0};
    CHECK_EQ(volume_integrity_check(VOLUME_SD, NULL, &stats), VOLUME_OK);
    CHECK_EQ(stats.files, 0);
    CHECK_EQ(stats.bytes, 0);

    CHECK_EQ(fat_mkdir("/DIR"), FAT_OK);
    CHECK_EQ(fat_create("/DIR/ONE.TXT", payload, sizeof payload), FAT_OK);
    CHECK_EQ(fat_create("/TWO.TXT", payload, sizeof payload), FAT_OK);
    CHECK_EQ(volume_integrity_check(VOLUME_SD, NULL, &stats), VOLUME_OK);
    CHECK_EQ(stats.files, 2);
    CHECK_EQ(stats.bytes, 2u * sizeof payload);

    int allowed = 1;
    volume_copy_opts_t opts = {.cancelled = cancel_now, .cancelled_ctx = &allowed};
    CHECK_EQ(volume_integrity_check(VOLUME_SD, &opts, &stats), VOLUME_ERR_CANCELLED);

    CHECK(ramdisk_write("RCHECK", payload, sizeof payload));
    CHECK_EQ(volume_integrity_check(VOLUME_RAM, NULL, &stats), VOLUME_OK);
    CHECK(stats.files >= 1);
    CHECK(stats.bytes >= sizeof payload);
    CHECK_EQ(volume_integrity_check(VOLUME_COUNT, NULL, &stats), VOLUME_ERR_INVALID);

    test_sd_fail_reads(true);
    CHECK(volume_integrity_check(VOLUME_SD, NULL, &stats) != VOLUME_OK);
    test_sd_fail_reads(false);

    reset_volumes();
    char path[2 * 17 + 1] = {0};
    for (unsigned i = 0; i < 16; ++i) {
        strcat(path, "/D");
        CHECK_EQ(fat_mkdir(path), FAT_OK);
    }
    CHECK_EQ(volume_integrity_check(VOLUME_SD, NULL, &stats), VOLUME_OK);
    strcat(path, "/D");
    CHECK_EQ(fat_mkdir(path), FAT_OK);
    CHECK_EQ(volume_integrity_check(VOLUME_SD, NULL, &stats), VOLUME_ERR_LIMIT);
}

static void test_trash_restore(void) {
    reset_volumes();
    CHECK_EQ(fat_mkdir("/DIR1"), FAT_OK);
    CHECK_EQ(fat_mkdir("/DIR2"), FAT_OK);
    CHECK_EQ(fat_create("/DIR1/A.TXT", payload, sizeof payload), FAT_OK);
    CHECK_EQ(fat_create("/DIR2/A.TXT", payload, sizeof payload), FAT_OK);

    char name[64] = "";
    CHECK_EQ(volume_trash(VOLUME_SD, "/DIR1/A.TXT", NULL, name, sizeof name), VOLUME_OK);
    CHECK_STR_EQ(name, "A.TXT");
    fat_file_t probe;
    CHECK(fat_open("/DIR1/A.TXT", &probe) != FAT_OK);
    uint8_t buf[64];
    size_t got = 0;
    read_sd_file("/TRASH/A.TXT", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof payload);
    CHECK(memcmp(buf, payload, sizeof payload) == 0);

    char name2[64] = "";
    CHECK_EQ(volume_trash(VOLUME_SD, "/DIR2/A.TXT", NULL, name2, sizeof name2), VOLUME_OK);
    CHECK_STR_EQ(name2, "A.TXT~1");

    CHECK_EQ(fat_create("/EXIST.TXT", payload, sizeof payload), FAT_OK);
    CHECK_EQ(volume_restore(VOLUME_SD, "A.TXT", "/EXIST.TXT", NULL), VOLUME_ERR_EXISTS);
    CHECK_EQ(fat_open("/TRASH/A.TXT", &probe), FAT_OK);

    CHECK_EQ(volume_restore(VOLUME_SD, "A.TXT", "/OUT.TXT", NULL), VOLUME_OK);
    read_sd_file("/OUT.TXT", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof payload);
    CHECK(memcmp(buf, payload, sizeof payload) == 0);
    CHECK(fat_open("/TRASH/A.TXT", &probe) != FAT_OK);

    CHECK_EQ(volume_restore(VOLUME_SD, "MISSING", "/X.TXT", NULL), VOLUME_ERR_NOT_FOUND);
    CHECK_EQ(volume_restore(VOLUME_SD, "../x", "/X.TXT", NULL), VOLUME_ERR_INVALID);
    CHECK_EQ(volume_restore(VOLUME_RAM, "A.TXT", "/X.TXT", NULL), VOLUME_ERR_UNSUPPORTED);
    CHECK_EQ(volume_trash(VOLUME_RAM, "X", NULL, NULL, 0), VOLUME_ERR_UNSUPPORTED);
    CHECK_EQ(volume_trash(VOLUME_SD, "/TRASH/A.TXT~1", NULL, NULL, 0), VOLUME_ERR_INVALID);
    CHECK_EQ(volume_trash(VOLUME_SD, "/DIR1", NULL, NULL, 0), VOLUME_ERR_UNSUPPORTED);

    CHECK_EQ(fat_mkdir("/CANCEL"), FAT_OK);
    CHECK_EQ(fat_create("/CANCEL/A.TXT", payload, sizeof payload), FAT_OK);
    int allowed = 0;
    volume_copy_opts_t opts = {.cancelled = cancel_now, .cancelled_ctx = &allowed};
    char name3[64] = "";
    CHECK_EQ(volume_trash(VOLUME_SD, "/CANCEL/A.TXT", &opts, name3, sizeof name3),
             VOLUME_ERR_CANCELLED);
    CHECK_EQ(fat_open("/CANCEL/A.TXT", &probe), FAT_OK);

    allowed = 0;
    CHECK_EQ(volume_restore(VOLUME_SD, "A.TXT~1", "/RESTC.TXT", &opts), VOLUME_ERR_CANCELLED);
    CHECK_EQ(fat_open("/TRASH/A.TXT~1", &probe), FAT_OK);
    CHECK(fat_open("/RESTC.TXT", &probe) != FAT_OK);
}

static void test_document_snapshots(void) {
    reset_volumes();
    const uint8_t first[] = "first version of notes";
    const uint8_t second[] = "second version of notes, longer than the first";
    uint16_t id = 0;
    uint32_t size = 0;
    size_t count = 99;
    CHECK_EQ(volume_snapshot_list(VOLUME_SD, "/NOTES.TXT", NULL, NULL, 0, &count), VOLUME_OK);
    CHECK_EQ(count, 0);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/MISSING.TXT", NULL, &id, &size),
             VOLUME_ERR_NOT_FOUND);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/", NULL, &id, &size), VOLUME_ERR_INVALID);
    CHECK_EQ(volume_snapshot_save(VOLUME_RAM, "/NOTES.TXT", NULL, &id, &size),
             VOLUME_ERR_UNSUPPORTED);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/SNAPSHOTS/X.TXT", NULL, &id, &size),
             VOLUME_ERR_INVALID);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/snapshots/X.TXT", NULL, &id, &size),
             VOLUME_ERR_INVALID);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/A/../B.TXT", NULL, &id, &size), VOLUME_ERR_INVALID);
    CHECK_EQ(volume_snapshot_list(VOLUME_COUNT, "/NOTES.TXT", NULL, NULL, 0, &count),
             VOLUME_ERR_INVALID);
    CHECK_EQ(fat_mkdir("/DIR"), FAT_OK);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/DIR", NULL, &id, &size), VOLUME_ERR_UNSUPPORTED);

    CHECK_EQ(fat_create("/NOTES.TXT", first, sizeof first), FAT_OK);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/NOTES.TXT", NULL, &id, &size), VOLUME_OK);
    CHECK_EQ(id, 1);
    CHECK_EQ(size, sizeof first);
    uint8_t buf[128];
    size_t got = 0;
    read_sd_file("/SNAPSHOTS/NOTES.TXT/0001.SNP", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof first);
    CHECK(memcmp(buf, first, sizeof first) == 0);

    CHECK_EQ(fat_write_atomic("/NOTES.TXT", second, sizeof second), FAT_OK);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/NOTES.TXT", NULL, &id, &size), VOLUME_OK);
    CHECK_EQ(id, 2);
    CHECK_EQ(size, sizeof second);

    volume_snapshot_info_t list[4] = {0};
    CHECK_EQ(volume_snapshot_list(VOLUME_SD, "/NOTES.TXT", NULL, list, 4, &count), VOLUME_OK);
    CHECK_EQ(count, 2);
    CHECK_EQ(list[0].id, 1);
    CHECK_EQ(list[0].size, sizeof first);
    CHECK_EQ(list[1].id, 2);
    CHECK_EQ(list[1].size, sizeof second);
    CHECK_EQ(volume_snapshot_list(VOLUME_SD, "/NOTES.TXT", NULL, list, 1, &count),
             VOLUME_ERR_TOO_LARGE);
    CHECK_EQ(count, 2);
    CHECK_EQ(volume_snapshot_list(VOLUME_SD, "/NOTES.TXT", NULL, NULL, 0, &count), VOLUME_OK);
    CHECK_EQ(count, 2);

    CHECK_EQ(volume_snapshot_restore(VOLUME_SD, "/NOTES.TXT", 1, "/RESTORED.TXT", NULL), VOLUME_OK);
    read_sd_file("/RESTORED.TXT", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof first);
    CHECK(memcmp(buf, first, sizeof first) == 0);
    fat_file_t probe;
    CHECK_EQ(fat_open("/SNAPSHOTS/NOTES.TXT/0001.SNP", &probe), FAT_OK);
    CHECK_EQ(volume_snapshot_restore(VOLUME_SD, "/NOTES.TXT", 1, "/RESTORED.TXT", NULL),
             VOLUME_ERR_EXISTS);
    CHECK_EQ(volume_snapshot_restore(VOLUME_SD, "/NOTES.TXT", 99, "/NOPE.TXT", NULL),
             VOLUME_ERR_NOT_FOUND);
    CHECK_EQ(volume_snapshot_restore(VOLUME_SD, "/NOTES.TXT", 0, "/NOPE.TXT", NULL),
             VOLUME_ERR_INVALID);
    CHECK_EQ(volume_snapshot_restore(VOLUME_SD, "/NOTES.TXT", 1, "/SNAPSHOTS/X.TXT", NULL),
             VOLUME_ERR_INVALID);
    CHECK_EQ(volume_snapshot_restore(VOLUME_SD, "/NOTES.TXT", 1, "/snapshots/X.TXT", NULL),
             VOLUME_ERR_INVALID);
    CHECK_EQ(volume_snapshot_restore(VOLUME_RAM, "/NOTES.TXT", 1, "/X.TXT", NULL),
             VOLUME_ERR_UNSUPPORTED);
    CHECK_EQ(volume_snapshot_restore(VOLUME_SD, "/NOTES.TXT", 1, "/DIR", NULL), VOLUME_ERR_EXISTS);

    CHECK_EQ(fat_mkdir("/My Folder"), FAT_OK);
    CHECK_EQ(fat_create("/My Folder/My Document.txt", first, sizeof first), FAT_OK);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/My Folder/My Document.txt", NULL, &id, &size),
             VOLUME_OK);
    CHECK_EQ(id, 1);
    read_sd_file("/SNAPSHOTS/My Folder/My Document.txt/0001.SNP", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof first);
    CHECK(memcmp(buf, first, sizeof first) == 0);
    CHECK_EQ(volume_snapshot_restore(VOLUME_SD, "/My Folder/My Document.txt", 1,
                                     "/My Folder/Restored copy.txt", NULL),
             VOLUME_OK);
    read_sd_file("/My Folder/Restored copy.txt", buf, sizeof buf, &got);
    CHECK_EQ(got, sizeof first);
    CHECK(memcmp(buf, first, sizeof first) == 0);

    CHECK_EQ(fat_create("/EMPTY.TXT", NULL, 0), FAT_OK);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/EMPTY.TXT", NULL, &id, &size), VOLUME_OK);
    CHECK_EQ(id, 1);
    CHECK_EQ(size, 0);
    CHECK_EQ(fat_open("/SNAPSHOTS/EMPTY.TXT/0001.SNP", &probe), FAT_OK);
    CHECK_EQ(probe.size, 0);
    CHECK_EQ(volume_snapshot_restore(VOLUME_SD, "/EMPTY.TXT", 1, "/EMPTY2.TXT", NULL), VOLUME_OK);
    CHECK_EQ(fat_open("/EMPTY2.TXT", &probe), FAT_OK);
    CHECK_EQ(probe.size, 0);

    CHECK_EQ(volume_snapshot_delete(VOLUME_SD, "/NOTES.TXT", 1, NULL), VOLUME_OK);
    CHECK(fat_open("/SNAPSHOTS/NOTES.TXT/0001.SNP", &probe) != FAT_OK);
    CHECK_EQ(volume_snapshot_delete(VOLUME_SD, "/NOTES.TXT", 1, NULL), VOLUME_ERR_NOT_FOUND);
    CHECK_EQ(volume_snapshot_delete(VOLUME_SD, "/NOTES.TXT", 0, NULL), VOLUME_ERR_INVALID);
    CHECK_EQ(fat_open("/NOTES.TXT", &probe), FAT_OK);
    CHECK_EQ(probe.size, sizeof second);
    CHECK_EQ(volume_snapshot_list(VOLUME_SD, "/NOTES.TXT", NULL, list, 4, &count), VOLUME_OK);
    CHECK_EQ(count, 1);
    CHECK_EQ(list[0].id, 2);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/NOTES.TXT", NULL, &id, &size), VOLUME_OK);
    CHECK_EQ(id, 3);
    CHECK_EQ(volume_snapshot_list(VOLUME_SD, "/NOTES.TXT", NULL, list, 4, &count), VOLUME_OK);
    CHECK_EQ(count, 2);
    CHECK_EQ(list[0].id, 2);
    CHECK_EQ(list[1].id, 3);

    int allowed = 3;
    volume_copy_opts_t opts = {.cancelled = cancel_now, .cancelled_ctx = &allowed};
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/NOTES.TXT", &opts, &id, &size),
             VOLUME_ERR_CANCELLED);
    CHECK_EQ(id, 0);
    CHECK_EQ(volume_snapshot_list(VOLUME_SD, "/NOTES.TXT", NULL, list, 4, &count), VOLUME_OK);
    CHECK_EQ(count, 2);
    CHECK(fat_open("/SNAPSHOTS/NOTES.TXT/0004.SNP", &probe) != FAT_OK);
    allowed = 0;
    CHECK_EQ(volume_snapshot_restore(VOLUME_SD, "/NOTES.TXT", 2, "/RESTORED2.TXT", &opts),
             VOLUME_ERR_CANCELLED);
    CHECK(fat_open("/RESTORED2.TXT", &probe) != FAT_OK);
    allowed = 0;
    CHECK_EQ(volume_snapshot_delete(VOLUME_SD, "/NOTES.TXT", 2, &opts), VOLUME_ERR_CANCELLED);
    CHECK_EQ(fat_open("/SNAPSHOTS/NOTES.TXT/0002.SNP", &probe), FAT_OK);
    allowed = 0;
    CHECK_EQ(volume_snapshot_list(VOLUME_SD, "/NOTES.TXT", &opts, list, 4, &count),
             VOLUME_ERR_CANCELLED);

    reset_volumes();
    CHECK_EQ(fat_create("/LIM.TXT", payload, sizeof payload), FAT_OK);
    for (unsigned i = 0; i < VOLUME_SNAPSHOT_LIMIT; i++) {
        CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/LIM.TXT", NULL, &id, &size), VOLUME_OK);
        CHECK_EQ(id, i + 1);
    }
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/LIM.TXT", NULL, &id, &size), VOLUME_ERR_LIMIT);
    CHECK_EQ(volume_snapshot_list(VOLUME_SD, "/LIM.TXT", NULL, NULL, 0, &count), VOLUME_OK);
    CHECK_EQ(count, VOLUME_SNAPSHOT_LIMIT);
    CHECK_EQ(volume_snapshot_delete(VOLUME_SD, "/LIM.TXT", 1, NULL), VOLUME_OK);
    CHECK_EQ(volume_snapshot_save(VOLUME_SD, "/LIM.TXT", NULL, &id, &size), VOLUME_OK);
    CHECK_EQ(id, VOLUME_SNAPSHOT_LIMIT + 1u);
}

#include "core/jobs.h"
static void test_copy_job(void) {
    reset_volumes();
    static uint8_t data[1025], check[1025];
    for (unsigned i = 0; i < sizeof data; i++)
        data[i] = (uint8_t)(i * 7);
    CHECK_EQ(fat_create("/A", data, sizeof data), FAT_OK);
    copy_job_t job = {0};
    fat_file_t f;
    for (int mode = 0; mode < 6; mode++) {
        CHECK_EQ(copy_begin(&job, "/A", "/B"), FAT_OK);
        CHECK_EQ(copy_begin(&job, "/A", "/C"), FAT_ERR_EXISTS);
        CHECK_EQ(copy_tick(&job), FAT_OK);
        CHECK_EQ(job.offset, 512);
        job.paused = true;
        CHECK_EQ(copy_tick(&job), FAT_OK);
        CHECK_EQ(job.offset, 512);
        job.paused = false;
        if (mode == 0) {
            copy_cancel(&job);
            copy_cancel(&job);
        }
        if (mode == 1) {
            CHECK_EQ(fat_mount(), FAT_OK);
            CHECK_EQ(copy_tick(&job), FAT_ERR_IO);
        }
        if (mode == 2) {
            test_sd_offline(true);
            CHECK_EQ(copy_tick(&job), FAT_ERR_IO);
            test_sd_offline(false);
        }
        if (mode == 3) {
            CHECK_EQ(fat_create("/C", data, 1), FAT_OK);
            CHECK_EQ(copy_tick(&job), FAT_ERR_IO);
        }
        if (mode >= 4) {
            CHECK_EQ(copy_tick(&job), FAT_OK);
            CHECK_EQ(copy_tick(&job), FAT_OK);
            test_sd_fail_writes(mode == 4);
            fat_result_t result = copy_tick(&job);
            test_sd_fail_writes(false);
            if (mode == 4) CHECK(result != FAT_OK);
            else
                CHECK_EQ(result, FAT_OK);
        }
        CHECK(!job.data);
        if (mode < 5) CHECK_EQ(fat_open("/B", &f), FAT_ERR_NOTFOUND);
    }
    CHECK_EQ(copy_begin(&job, "/A", "/B"), FAT_ERR_EXISTS);
    size_t len;
    read_sd_file("/B", check, sizeof check, &len);
    CHECK_EQ(len, sizeof data);
    CHECK(!memcmp(data, check, sizeof data));
}
void test_volume(void) {
    test_copy_job();
    test_volume_query();
    test_volume_parse_path();
    test_copy_between_volumes();
    test_copy_errors();
    test_copy_cancel();
    test_copy_no_space();
    test_copy_empty();
    test_copy_tree();
    test_integrity_check();
    test_trash_restore();
    test_document_snapshots();
}
