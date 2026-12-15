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

void test_volume(void) {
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
}
