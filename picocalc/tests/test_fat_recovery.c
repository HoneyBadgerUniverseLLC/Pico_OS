/*
 * test_fat_recovery.c — disposable FAT16/FAT32 recovery-log fixtures.
 *
 * Exercises the isolated serialized before-image recovery log against real
 * FAT images built by fat.c. The log region lives inside FAT reserved
 * sectors and is not linked into the firmware image.
 */

#include "core/recovery_log.h"
#include "fat.h"
#include "sd.h"
#include "test_sd.h"
#include "test_util.h"

#include <stdlib.h>
#include <string.h>

#define REC_FIXED_PATH "/Recovery document.txt"
#define REC_OLD_LEN 513u
#define REC_NEW_LEN 1025u
#define REC_RESERVED 32u
#define REC_LOG_LBA 16u
#define REC_LOG_SECTORS 16u
#define REC_FAT16_TOTAL 6000u
#define REC_FAT16_FAT_SIZE 24u
#define REC_FAT16_ROOT_ENTRIES 512u
#define REC_FAT32_FAT_SIZE 512u
#define REC_FAT32_CLUSTERS 65526u
#define REC_FAT32_TOTAL (REC_RESERVED + 2u * REC_FAT32_FAT_SIZE + REC_FAT32_CLUSTERS)

typedef struct {
    bool fat32;
    uint32_t total_sectors;
    uint32_t reserved;
    uint32_t fat_size;
    uint32_t root_entries;
    uint32_t root_lba;
    uint32_t data_lba;
    uint32_t root_cluster;
    uint32_t spc;
    uint32_t cluster_count;
    uint32_t log_lba;
    uint32_t log_sectors;
    uint64_t volume_id;
} fat_fixture_t;

typedef struct {
    uint32_t writes;
} io_stats_t;

typedef struct {
    uint32_t fat_copy_differences;
    uint32_t leaked_clusters;
    uint32_t cross_linked_clusters;
    uint32_t bad_chains;
    uint32_t chain_length_errors;
} fat_integrity_t;

typedef enum {
    FILE_STATE_OTHER = 0,
    FILE_STATE_OLD,
    FILE_STATE_NEW,
} file_state_t;

typedef enum {
    MUT_ZERO_HEADER = 0,
    MUT_PARTIAL_HEADER,
    MUT_BAD_VERSION,
    MUT_BAD_STATE,
    MUT_BAD_HEADER_CRC,
    MUT_COUNT_ZERO,
    MUT_COUNT_LARGE,
    MUT_TARGET_IN_LOG,
    MUT_TARGET_OUT_OF_RANGE,
    MUT_DUPLICATE_TARGET,
    MUT_BAD_PAYLOAD_CRC,
    MUT_BAD_GEOMETRY_LOG_SECTORS,
    MUT_BAD_GEOMETRY_MEDIA,
    MUT_RESERVED_STATE_BYTE,
    MUT_RECORD_RESERVED,
    MUT_COUNT,
} mutation_t;

static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void fill_payload(uint8_t *buf, size_t len, uint8_t seed) {
    for (size_t i = 0; i < len; i++)
        buf[i] = (uint8_t)(seed + (uint8_t)(i * 37u) + (uint8_t)(i >> 5));
}

static const uint8_t *disk_start(void) {
    return test_sd_sector(0);
}

static size_t fixture_bytes(const fat_fixture_t *fx) {
    return (size_t)fx->total_sectors * RECOVERY_LOG_SECTOR_SIZE;
}

static uint32_t fixture_cluster_lba(const fat_fixture_t *fx, uint32_t cluster) {
    return fx->data_lba + (cluster - 2u) * fx->spc;
}

static bool lba_in_log_region(const fat_fixture_t *fx, uint32_t lba) {
    return lba >= fx->log_lba && lba - fx->log_lba < fx->log_sectors;
}

static bool lba_is_fat(const fat_fixture_t *fx, uint32_t lba) {
    return lba >= fx->reserved && lba - fx->reserved < 2u * fx->fat_size;
}

static bool lba_is_root_dir(const fat_fixture_t *fx, uint32_t lba) {
    if (fx->fat32) {
        uint32_t first = fixture_cluster_lba(fx, fx->root_cluster);
        return lba >= first && lba - first < fx->spc;
    }
    uint32_t root_sectors = (fx->root_entries * 32u + 511u) / 512u;
    return lba >= fx->root_lba && lba - fx->root_lba < root_sectors;
}

static bool fixture_begin(fat_fixture_t *fx, bool fat32, uint32_t log_sectors) {
    memset(fx, 0, sizeof *fx);
    fx->fat32 = fat32;
    fx->reserved = REC_RESERVED;
    fx->spc = 1;
    fx->log_lba = REC_LOG_LBA;
    fx->log_sectors = log_sectors;
    if (fat32) {
        fx->fat_size = REC_FAT32_FAT_SIZE;
        fx->root_entries = 0;
        fx->total_sectors = REC_FAT32_TOTAL;
        fx->root_cluster = 2;
        fx->data_lba = fx->reserved + 2u * fx->fat_size;
        fx->root_lba = fx->data_lba;
        fx->cluster_count = fx->total_sectors - fx->data_lba;
    } else {
        fx->fat_size = REC_FAT16_FAT_SIZE;
        fx->root_entries = REC_FAT16_ROOT_ENTRIES;
        fx->total_sectors = REC_FAT16_TOTAL;
        fx->root_cluster = 0;
        fx->root_lba = fx->reserved + 2u * fx->fat_size;
        uint32_t root_sectors = (fx->root_entries * 32u + 511u) / 512u;
        fx->data_lba = fx->root_lba + root_sectors;
        fx->cluster_count = (fx->total_sectors - fx->data_lba) / fx->spc;
    }
    if (log_sectors < 2 || log_sectors > RECOVERY_LOG_MAX_SECTORS) return false;
    if (fx->log_lba + fx->log_sectors > fx->reserved) return false;
    if (!test_sd_resize(fx->total_sectors)) return false;

    fx->volume_id = ((fat32 ? 0x53415432ULL : 0x53415431ULL) << 32) |
                    ((uint64_t)fx->total_sectors << 4) | (uint64_t)log_sectors;
    uint8_t *boot = test_sd_sector(0);
    wr16(boot + 11, 512);
    boot[13] = (uint8_t)fx->spc;
    wr16(boot + 14, (uint16_t)fx->reserved);
    boot[16] = 2;
    wr16(boot + 17, (uint16_t)fx->root_entries);
    boot[21] = 0xF8;
    wr16(boot + 24, 63);
    wr16(boot + 26, 255);
    if (fat32) {
        wr16(boot + 19, 0);
        wr16(boot + 22, 0);
        wr32(boot + 32, fx->total_sectors);
        wr32(boot + 36, fx->fat_size);
        wr32(boot + 44, fx->root_cluster);
        wr16(boot + 48, 0xFFFF);
    } else {
        wr16(boot + 19, (uint16_t)fx->total_sectors);
        wr16(boot + 22, (uint16_t)fx->fat_size);
    }
    boot[64] = 0x80;
    boot[66] = 0x29;
    wr32(boot + 67, (uint32_t)fx->volume_id);
    memcpy(boot + 71, "SATCHEL4   ", 11);
    memcpy(boot + 82, fat32 ? "FAT32   " : "FAT16   ", 8);
    boot[510] = 0x55;
    boot[511] = 0xAA;

    for (unsigned copy = 0; copy < 2u; copy++) {
        uint8_t *fat = test_sd_sector(fx->reserved + copy * fx->fat_size);
        if (fat32) {
            wr32(fat + 0, 0x0FFFFFF8u);
            wr32(fat + 4, 0x0FFFFFFFu);
            wr32(fat + 8, 0x0FFFFFFFu);
        } else {
            wr16(fat + 0, 0xFFF8u);
            wr16(fat + 2, 0xFFFFu);
        }
    }
    test_sd_budget(-1);
    test_sd_reset_counters();
    return true;
}

static uint32_t fat_entry_raw(const fat_fixture_t *fx, const uint8_t *disk, unsigned copy,
                              uint32_t cluster) {
    const uint8_t *fat =
        disk + (size_t)(fx->reserved + copy * fx->fat_size) * RECOVERY_LOG_SECTOR_SIZE;
    if (fx->fat32) return rd32(fat + (size_t)cluster * 4u) & 0x0FFFFFFFu;
    return rd16(fat + (size_t)cluster * 2u);
}

static bool fat_entry_raw_eoc(const fat_fixture_t *fx, uint32_t value) {
    if (fx->fat32) return value >= 0x0FFFFFF8u;
    return (uint16_t)value >= 0xFFF8u;
}

static bool fixture_io_read(void *ctx, uint32_t lba, uint8_t *buf) {
    (void)ctx;
    return sd_read_block(lba, buf) == SD_OK;
}

static bool fixture_io_write(void *ctx, uint32_t lba, const uint8_t *buf) {
    io_stats_t *stats = ctx;
    if (sd_write_block(lba, buf) != SD_OK) return false;
    if (stats) stats->writes++;
    return true;
}

static recovery_log_io_t fixture_io(io_stats_t *stats) {
    recovery_log_io_t io;
    io.read_sector = fixture_io_read;
    io.write_sector = fixture_io_write;
    io.ctx = stats;
    io.media_sectors = test_sd_sectors();
    return io;
}

static bool image_matches_disk(const uint8_t *image, size_t bytes) {
    return memcmp(disk_start(), image, bytes) == 0;
}

static bool images_match_outside_log(const fat_fixture_t *fx, const uint8_t *a, const uint8_t *b) {
    for (uint32_t lba = 0; lba < fx->total_sectors; lba++) {
        if (lba_in_log_region(fx, lba)) continue;
        size_t off = (size_t)lba * RECOVERY_LOG_SECTOR_SIZE;
        if (memcmp(a + off, b + off, RECOVERY_LOG_SECTOR_SIZE) != 0) return false;
    }
    return true;
}

static bool fixture_file_state(const uint8_t *old_data, size_t old_len, const uint8_t *new_data,
                               size_t new_len, file_state_t *state) {
    *state = FILE_STATE_OTHER;
    if (fat_mount() != FAT_OK) return false;
    fat_file_t file;
    if (fat_open(REC_FIXED_PATH, &file) != FAT_OK) return false;
    uint8_t buf[REC_NEW_LEN];
    if (file.size > sizeof buf) return false;
    int32_t got = fat_read(&file, buf, file.size);
    if (file.size != 0 && (got < 0 || (uint32_t)got != file.size)) return false;
    if (file.size == old_len && memcmp(buf, old_data, old_len) == 0) {
        *state = FILE_STATE_OLD;
        return true;
    }
    if (file.size == new_len && memcmp(buf, new_data, new_len) == 0) {
        *state = FILE_STATE_NEW;
        return true;
    }
    return false;
}

static bool integrity_clean(const fat_integrity_t *integrity) {
    return integrity->fat_copy_differences == 0 && integrity->leaked_clusters == 0 &&
           integrity->cross_linked_clusters == 0 && integrity->bad_chains == 0 &&
           integrity->chain_length_errors == 0;
}

static bool integrity_handle_entry(const fat_fixture_t *fx, const uint8_t *disk, uint8_t *owner,
                                   const uint8_t *entry, unsigned depth, fat_integrity_t *out);

static void integrity_scan_chain(const fat_fixture_t *fx, const uint8_t *disk, uint8_t *owner,
                                 uint32_t start, unsigned depth, fat_integrity_t *out) {
    if (start < 2 || start >= fx->cluster_count + 2) {
        out->bad_chains++;
        return;
    }
    if (depth > 24) {
        out->bad_chains++;
        return;
    }
    uint32_t cur = start;
    uint32_t steps = 0;
    while (cur >= 2 && cur < fx->cluster_count + 2) {
        if (owner[cur]) {
            out->cross_linked_clusters++;
            return;
        }
        owner[cur] = 1;
        if (++steps > fx->cluster_count) {
            out->bad_chains++;
            return;
        }
        uint32_t lba = fixture_cluster_lba(fx, cur);
        for (uint32_t s = 0; s < fx->spc; s++) {
            const uint8_t *sec = disk + (size_t)(lba + s) * RECOVERY_LOG_SECTOR_SIZE;
            for (unsigned i = 0; i < 16; i++) {
                if (!integrity_handle_entry(fx, disk, owner, sec + i * 32u, depth + 1, out)) return;
            }
        }
        uint32_t next = fat_entry_raw(fx, disk, 0, cur);
        if (fat_entry_raw_eoc(fx, next)) break;
        if (next < 2 || next >= fx->cluster_count + 2) {
            out->bad_chains++;
            break;
        }
        cur = next;
    }
}

static bool integrity_handle_entry(const fat_fixture_t *fx, const uint8_t *disk, uint8_t *owner,
                                   const uint8_t *entry, unsigned depth, fat_integrity_t *out) {
    if (entry[0] == 0x00) return false;
    if (entry[0] == 0xE5) return true;
    uint8_t attr = entry[11];
    if (attr == 0x0F || (attr & 0x08)) return true;
    if (entry[0] == '.' && (entry[1] == ' ' || (entry[1] == '.' && entry[2] == ' '))) return true;

    uint32_t first = ((uint32_t)rd16(entry + 20) << 16) | rd16(entry + 26);
    uint32_t size = rd32(entry + 28);
    if (attr & 0x10) {
        integrity_scan_chain(fx, disk, owner, first, depth, out);
        return true;
    }

    uint32_t cluster_bytes = fx->spc * RECOVERY_LOG_SECTOR_SIZE;
    uint32_t expected = size ? (size + cluster_bytes - 1u) / cluster_bytes : 0;
    if (first == 0) {
        if (expected != 0) out->chain_length_errors++;
        return true;
    }
    if (first < 2 || first >= fx->cluster_count + 2) {
        out->bad_chains++;
        return true;
    }
    uint32_t cur = first;
    uint32_t len = 0;
    for (;;) {
        if (cur < 2 || cur >= fx->cluster_count + 2) {
            out->bad_chains++;
            break;
        }
        if (owner[cur]) {
            out->cross_linked_clusters++;
            break;
        }
        owner[cur] = 1;
        if (++len > fx->cluster_count) {
            out->bad_chains++;
            break;
        }
        uint32_t next = fat_entry_raw(fx, disk, 0, cur);
        if (fat_entry_raw_eoc(fx, next)) break;
        if (next == 0 || next < 2 || next >= fx->cluster_count + 2) {
            out->bad_chains++;
            break;
        }
        cur = next;
    }
    if (len != expected) out->chain_length_errors++;
    return true;
}

static fat_integrity_t fixture_integrity(const fat_fixture_t *fx) {
    fat_integrity_t out = {0};
    const uint8_t *disk = disk_start();
    for (uint32_t s = 0; s < fx->fat_size; s++) {
        size_t off1 = (size_t)(fx->reserved + s) * RECOVERY_LOG_SECTOR_SIZE;
        size_t off2 = (size_t)(fx->reserved + fx->fat_size + s) * RECOVERY_LOG_SECTOR_SIZE;
        if (memcmp(disk + off1, disk + off2, RECOVERY_LOG_SECTOR_SIZE) != 0)
            out.fat_copy_differences++;
    }

    uint8_t *owner = calloc(fx->cluster_count + 2u, 1);
    CHECK(owner != NULL);
    if (!owner) return out;

    if (fx->fat32) {
        integrity_scan_chain(fx, disk, owner, fx->root_cluster, 0, &out);
    } else {
        uint32_t root_sectors = (fx->root_entries * 32u + 511u) / 512u;
        bool stop = false;
        for (uint32_t s = 0; s < root_sectors && !stop; s++) {
            const uint8_t *sec = disk + (size_t)(fx->root_lba + s) * RECOVERY_LOG_SECTOR_SIZE;
            for (unsigned i = 0; i < 16; i++) {
                if (!integrity_handle_entry(fx, disk, owner, sec + i * 32u, 0, &out)) {
                    stop = true;
                    break;
                }
            }
        }
    }

    for (uint32_t cluster = 2; cluster < fx->cluster_count + 2; cluster++) {
        uint32_t entry = fat_entry_raw(fx, disk, 0, cluster);
        if (entry != 0 && !owner[cluster]) out.leaked_clusters++;
    }
    free(owner);
    return out;
}

static bool fixture_build_final(fat_fixture_t *fx, const uint8_t *base, uint8_t *final_buf,
                                const uint8_t *new_data, size_t new_len, uint32_t *changed,
                                uint32_t *changed_count) {
    test_sd_copy_in(base);
    test_sd_budget(-1);
    test_sd_reset_counters();
    if (fat_mount() != FAT_OK) return false;
    if (fat_write_atomic(REC_FIXED_PATH, new_data, (uint32_t)new_len) != FAT_OK) return false;
    test_sd_budget(-1);
    test_sd_copy_out(final_buf);

    *changed_count = 0;
    for (uint32_t lba = 0; lba < fx->total_sectors; lba++) {
        size_t off = (size_t)lba * RECOVERY_LOG_SECTOR_SIZE;
        if (lba_in_log_region(fx, lba)) {
            if (memcmp(base + off, final_buf + off, RECOVERY_LOG_SECTOR_SIZE) != 0) return false;
            continue;
        }
        if (memcmp(base + off, final_buf + off, RECOVERY_LOG_SECTOR_SIZE) == 0) continue;
        if (*changed_count >= RECOVERY_LOG_MAX_RECORDS) return false;
        changed[(*changed_count)++] = lba;
    }
    return *changed_count > 0;
}

static recovery_log_result_t run_logged_transaction(const fat_fixture_t *fx, const uint8_t *base,
                                                    const uint8_t *final_buf,
                                                    const uint32_t *changed, uint32_t changed_count,
                                                    recovery_log_io_t *io) {
    recovery_log_t log;
    recovery_log_result_t r =
        recovery_log_begin(&log, io, fx->log_lba, fx->log_sectors, fx->volume_id);
    if (r != RECOVERY_LOG_OK) return r;
    for (uint32_t i = 0; i < changed_count; i++) {
        size_t off = (size_t)changed[i] * RECOVERY_LOG_SECTOR_SIZE;
        r = recovery_log_stage(&log, changed[i], base + off);
        if (r != RECOVERY_LOG_OK) return r;
    }
    r = recovery_log_arm(&log);
    if (r != RECOVERY_LOG_OK) return r;
    for (uint32_t i = 0; i < changed_count; i++) {
        size_t off = (size_t)changed[i] * RECOVERY_LOG_SECTOR_SIZE;
        if (sd_write_block(changed[i], final_buf + off) != SD_OK) return RECOVERY_LOG_ERR_IO;
    }
    r = recovery_log_commit(&log);
    if (r != RECOVERY_LOG_OK) return r;
    return recovery_log_clear(&log);
}

static bool make_targets_snapshot(const fat_fixture_t *fx, const uint8_t *base,
                                  const uint8_t *final_buf, const uint32_t *changed,
                                  uint32_t changed_count, bool commit, uint8_t *out) {
    test_sd_copy_in(base);
    test_sd_budget(-1);
    test_sd_reset_counters();
    io_stats_t stats = {0};
    recovery_log_io_t io = fixture_io(&stats);
    recovery_log_t log;
    if (recovery_log_begin(&log, &io, fx->log_lba, fx->log_sectors, fx->volume_id) !=
        RECOVERY_LOG_OK)
        return false;
    for (uint32_t i = 0; i < changed_count; i++) {
        size_t off = (size_t)changed[i] * RECOVERY_LOG_SECTOR_SIZE;
        if (recovery_log_stage(&log, changed[i], base + off) != RECOVERY_LOG_OK) return false;
    }
    if (recovery_log_arm(&log) != RECOVERY_LOG_OK) return false;
    for (uint32_t i = 0; i < changed_count; i++) {
        size_t off = (size_t)changed[i] * RECOVERY_LOG_SECTOR_SIZE;
        if (sd_write_block(changed[i], final_buf + off) != SD_OK) return false;
    }
    if (commit && recovery_log_commit(&log) != RECOVERY_LOG_OK) return false;
    test_sd_budget(-1);
    test_sd_copy_out(out);
    return true;
}

static void test_logged_cuts(bool fat32) {
    fat_fixture_t fx;
    memset(&fx, 0, sizeof fx);
    uint8_t old_data[REC_OLD_LEN];
    uint8_t new_data[REC_NEW_LEN];
    fill_payload(old_data, sizeof old_data, 0x31);
    fill_payload(new_data, sizeof new_data, 0x87);

    CHECK(fixture_begin(&fx, fat32, REC_LOG_SECTORS));
    size_t bytes = fixture_bytes(&fx);
    uint8_t *base = (uint8_t *)malloc(bytes);
    uint8_t *final_buf = (uint8_t *)malloc(bytes);
    uint8_t *post = (uint8_t *)malloc(bytes);
    CHECK(base != NULL && final_buf != NULL && post != NULL);
    if (!base || !final_buf || !post) {
        free(base);
        free(final_buf);
        free(post);
        return;
    }

    CHECK_EQ(fat_mount(), FAT_OK);
    CHECK_EQ(fat_create(REC_FIXED_PATH, old_data, sizeof old_data), FAT_OK);
    io_stats_t format_stats = {0};
    recovery_log_io_t format_io = fixture_io(&format_stats);
    CHECK_EQ(recovery_log_format(&format_io, fx.log_lba, fx.log_sectors, fx.volume_id),
             RECOVERY_LOG_OK);
    test_sd_budget(-1);
    test_sd_reset_counters();
    test_sd_copy_out(base);

    fat_usage_t geometry;
    CHECK_EQ(fat_geometry(&geometry), FAT_OK);
    CHECK_EQ(geometry.fat32, fat32);
    CHECK(geometry.total_bytes > 0);

    uint32_t changed[RECOVERY_LOG_MAX_RECORDS];
    uint32_t changed_count = 0;
    CHECK(fixture_build_final(&fx, base, final_buf, new_data, sizeof new_data, changed,
                              &changed_count));
    CHECK(changed_count > 0);
    uint32_t capacity = fx.log_sectors - 1u;
    if (capacity > RECOVERY_LOG_MAX_RECORDS) capacity = RECOVERY_LOG_MAX_RECORDS;
    CHECK(changed_count <= capacity);
    bool saw_fat = false;
    bool saw_root = false;
    for (uint32_t i = 0; i < changed_count; i++) {
        if (lba_is_fat(&fx, changed[i])) saw_fat = true;
        if (lba_is_root_dir(&fx, changed[i])) saw_root = true;
    }
    CHECK(saw_fat);
    CHECK(saw_root);

    uint32_t total_writes = changed_count * 2u + 3u;
    test_sd_copy_in(base);
    test_sd_budget(-1);
    test_sd_reset_counters();
    io_stats_t run_stats = {0};
    recovery_log_io_t run_io = fixture_io(&run_stats);
    CHECK_EQ(run_logged_transaction(&fx, base, final_buf, changed, changed_count, &run_io),
             RECOVERY_LOG_OK);
    CHECK(images_match_outside_log(&fx, final_buf, disk_start()));
    CHECK_EQ(test_sd_writes_done(), total_writes);
    bool wrote_fat = false;
    bool wrote_root = false;
    for (uint32_t i = 0; i < test_sd_writes_done(); i++) {
        uint32_t lba = 0;
        if (!test_sd_write_lba(i, &lba)) continue;
        if (lba_is_fat(&fx, lba)) wrote_fat = true;
        if (lba_is_root_dir(&fx, lba)) wrote_root = true;
    }
    CHECK(wrote_fat);
    CHECK(wrote_root);

    file_state_t state = FILE_STATE_OTHER;
    CHECK(fixture_file_state(old_data, sizeof old_data, new_data, sizeof new_data, &state));
    CHECK_EQ(state, FILE_STATE_NEW);
    fat_integrity_t integrity = fixture_integrity(&fx);
    CHECK(integrity_clean(&integrity));

    io_stats_t clean_stats = {0};
    recovery_log_io_t clean_io = fixture_io(&clean_stats);
    recovery_log_report_t report;
    CHECK_EQ(recovery_log_recover(&clean_io, fx.log_lba, fx.log_sectors, fx.volume_id, &report),
             RECOVERY_LOG_CLEAN);
    CHECK_EQ(report.writes, 0);
    CHECK_EQ(clean_stats.writes, 0);

    uint32_t old_cuts = 0;
    uint32_t new_cuts = 0;
    uint32_t rollback_cuts = 0;
    uint32_t commit_cuts = 0;
    for (uint32_t cut = 0; cut <= total_writes; cut++) {
        test_sd_copy_in(base);
        test_sd_budget((int64_t)cut);
        io_stats_t cut_stats = {0};
        recovery_log_io_t cut_io = fixture_io(&cut_stats);
        (void)run_logged_transaction(&fx, base, final_buf, changed, changed_count, &cut_io);
        test_sd_budget(-1);

        test_sd_copy_out(post);
        test_sd_copy_in(post);

        io_stats_t recover_stats = {0};
        recovery_log_io_t recover_io = fixture_io(&recover_stats);
        recovery_log_report_t rec_report;
        recovery_log_result_t rr = recovery_log_recover(&recover_io, fx.log_lba, fx.log_sectors,
                                                        fx.volume_id, &rec_report);

        recovery_log_result_t expected_rr;
        bool expect_new = false;
        if (cut <= changed_count) {
            expected_rr = RECOVERY_LOG_CLEAN;
        } else if (cut <= changed_count * 2u + 1u) {
            expected_rr = RECOVERY_LOG_ROLLED_BACK;
        } else if (cut == changed_count * 2u + 2u) {
            expected_rr = RECOVERY_LOG_KEPT_COMMITTED;
            expect_new = true;
        } else {
            expected_rr = RECOVERY_LOG_CLEAN;
            expect_new = true;
        }
        CHECK_EQ(rr, expected_rr);
        if (rr == RECOVERY_LOG_ROLLED_BACK) {
            CHECK_EQ(rec_report.records_applied, changed_count);
            CHECK_EQ(rec_report.target_writes, changed_count);
            CHECK_EQ(rec_report.header_writes, 1);
            CHECK_EQ(rec_report.writes, changed_count + 1u);
            CHECK_EQ(recover_stats.writes, changed_count + 1u);
            rollback_cuts++;
        } else if (rr == RECOVERY_LOG_KEPT_COMMITTED) {
            CHECK_EQ(rec_report.target_writes, 0);
            CHECK_EQ(rec_report.header_writes, 1);
            CHECK_EQ(rec_report.writes, 1);
            CHECK_EQ(recover_stats.writes, 1);
            commit_cuts++;
        } else {
            CHECK_EQ(rec_report.writes, 0);
            CHECK_EQ(recover_stats.writes, 0);
        }
        if (expect_new) new_cuts++;
        else
            old_cuts++;

        test_sd_copy_out(post);
        test_sd_copy_in(post);
        CHECK(images_match_outside_log(&fx, expect_new ? final_buf : base, post));
        integrity = fixture_integrity(&fx);
        CHECK(integrity_clean(&integrity));

        bool state_ok =
            fixture_file_state(old_data, sizeof old_data, new_data, sizeof new_data, &state);
        CHECK(state_ok);
        CHECK_EQ(state, expect_new ? FILE_STATE_NEW : FILE_STATE_OLD);

        io_stats_t second_stats = {0};
        recovery_log_io_t second_io = fixture_io(&second_stats);
        recovery_log_report_t second_report;
        CHECK_EQ(recovery_log_recover(&second_io, fx.log_lba, fx.log_sectors, fx.volume_id,
                                      &second_report),
                 RECOVERY_LOG_CLEAN);
        CHECK_EQ(second_report.writes, 0);
        CHECK_EQ(second_stats.writes, 0);
        CHECK(image_matches_disk(post, bytes));

        bool state_after_ok =
            fixture_file_state(old_data, sizeof old_data, new_data, sizeof new_data, &state);
        CHECK(state_after_ok);
        CHECK_EQ(state, expect_new ? FILE_STATE_NEW : FILE_STATE_OLD);
    }
    CHECK(old_cuts > 0);
    CHECK(new_cuts > 0);
    CHECK(rollback_cuts > 0);
    CHECK(commit_cuts > 0);

    /* The restored image stays writable by the real FAT driver. */
    test_sd_copy_in(final_buf);
    test_sd_budget(-1);
    CHECK_EQ(fat_mount(), FAT_OK);
    const uint8_t extra[] = "post-recovery write";
    CHECK_EQ(fat_create("/AFTER.TXT", extra, sizeof extra), FAT_OK);
    fat_file_t check_file;
    CHECK_EQ(fat_open("/AFTER.TXT", &check_file), FAT_OK);
    uint8_t readback[sizeof extra];
    CHECK_EQ(fat_read(&check_file, readback, sizeof readback), (int32_t)sizeof extra);
    CHECK(memcmp(readback, extra, sizeof extra) == 0);
    integrity = fixture_integrity(&fx);
    CHECK(integrity_clean(&integrity));

    free(base);
    free(final_buf);
    free(post);
}

static void test_logged_bounds(void) {
    fat_fixture_t fx;
    memset(&fx, 0, sizeof fx);
    uint8_t old_data[REC_OLD_LEN];
    fill_payload(old_data, sizeof old_data, 0x11);
    CHECK(fixture_begin(&fx, false, 3));
    size_t bytes = fixture_bytes(&fx);
    uint8_t *base = (uint8_t *)malloc(bytes);
    CHECK(base != NULL);
    if (!base) return;
    CHECK_EQ(fat_mount(), FAT_OK);
    CHECK_EQ(fat_create(REC_FIXED_PATH, old_data, sizeof old_data), FAT_OK);
    io_stats_t format_stats = {0};
    recovery_log_io_t format_io = fixture_io(&format_stats);
    CHECK_EQ(recovery_log_format(&format_io, fx.log_lba, fx.log_sectors, fx.volume_id),
             RECOVERY_LOG_OK);
    test_sd_budget(-1);
    test_sd_reset_counters();
    test_sd_copy_out(base);

    io_stats_t stats = {0};
    recovery_log_io_t io = fixture_io(&stats);
    CHECK_EQ(recovery_log_format(&io, fx.log_lba, 1, fx.volume_id), RECOVERY_LOG_ERR_INVALID);
    CHECK_EQ(recovery_log_format(&io, fx.total_sectors - 1u, 4, fx.volume_id),
             RECOVERY_LOG_ERR_INVALID);
    CHECK_EQ(recovery_log_recover(&io, fx.log_lba, 1, fx.volume_id, NULL),
             RECOVERY_LOG_ERR_INVALID);

    recovery_log_t log;
    CHECK_EQ(recovery_log_begin(&log, &io, fx.log_lba, fx.log_sectors, fx.volume_id),
             RECOVERY_LOG_OK);
    CHECK_EQ(recovery_log_stage(&log, fx.root_lba, base + (size_t)fx.root_lba * 512u),
             RECOVERY_LOG_OK);
    CHECK_EQ(recovery_log_stage(&log, fx.root_lba, base + (size_t)fx.root_lba * 512u),
             RECOVERY_LOG_ERR_INVALID);
    CHECK_EQ(recovery_log_stage(&log, fx.log_lba, base), RECOVERY_LOG_ERR_INVALID);
    CHECK_EQ(recovery_log_stage(&log, fx.total_sectors, base), RECOVERY_LOG_ERR_INVALID);
    CHECK_EQ(recovery_log_stage(&log, fx.data_lba, base + (size_t)fx.data_lba * 512u),
             RECOVERY_LOG_OK);
    CHECK_EQ(recovery_log_stage(&log, fx.root_lba + 1u, base), RECOVERY_LOG_ERR_FULL);
    CHECK_EQ(recovery_log_clear(&log), RECOVERY_LOG_ERR_INVALID);
    CHECK_EQ(recovery_log_commit(&log), RECOVERY_LOG_ERR_INVALID);

    CHECK(images_match_outside_log(&fx, base, disk_start()));
    io_stats_t recover_stats = {0};
    recovery_log_io_t recover_io = fixture_io(&recover_stats);
    recovery_log_report_t report;
    CHECK_EQ(recovery_log_recover(&recover_io, fx.log_lba, fx.log_sectors, fx.volume_id, &report),
             RECOVERY_LOG_CLEAN);
    CHECK_EQ(report.writes, 0);
    CHECK_EQ(recover_stats.writes, 0);
    CHECK(images_match_outside_log(&fx, base, disk_start()));

    /* A write failure while staging leaves the CLEAR header and old file. */
    CHECK_EQ(recovery_log_begin(&log, &io, fx.log_lba, fx.log_sectors, fx.volume_id),
             RECOVERY_LOG_OK);
    test_sd_budget(0);
    CHECK_EQ(recovery_log_stage(&log, fx.root_lba, base + (size_t)fx.root_lba * 512u),
             RECOVERY_LOG_ERR_IO);
    test_sd_budget(-1);
    CHECK(images_match_outside_log(&fx, base, disk_start()));
    recover_stats = (io_stats_t){0};
    recover_io = fixture_io(&recover_stats);
    CHECK_EQ(recovery_log_recover(&recover_io, fx.log_lba, fx.log_sectors, fx.volume_id, &report),
             RECOVERY_LOG_CLEAN);
    CHECK_EQ(recover_stats.writes, 0);

    file_state_t state = FILE_STATE_OTHER;
    CHECK(fixture_file_state(old_data, sizeof old_data, old_data, sizeof old_data, &state));
    CHECK_EQ(state, FILE_STATE_OLD);
    fat_integrity_t integrity = fixture_integrity(&fx);
    CHECK(integrity_clean(&integrity));
    free(base);
}

static void test_full_media(bool fat32) {
    fat_fixture_t fx;
    memset(&fx, 0, sizeof fx);
    uint8_t old_data[REC_OLD_LEN];
    uint8_t new_data[REC_NEW_LEN];
    fill_payload(old_data, sizeof old_data, 0x22);
    fill_payload(new_data, sizeof new_data, 0x66);
    CHECK(fixture_begin(&fx, fat32, REC_LOG_SECTORS));
    size_t bytes = fixture_bytes(&fx);
    uint8_t *base = (uint8_t *)malloc(bytes);
    CHECK(base != NULL);
    if (!base) return;
    CHECK_EQ(fat_mount(), FAT_OK);
    CHECK_EQ(fat_create(REC_FIXED_PATH, old_data, sizeof old_data), FAT_OK);

    const uint8_t *disk = disk_start();
    for (unsigned copy = 0; copy < 2u; copy++) {
        uint8_t *fat = test_sd_sector(fx.reserved + copy * fx.fat_size);
        for (uint32_t cluster = 2; cluster < fx.cluster_count + 2; cluster++) {
            if (fat32) {
                uint32_t value = rd32(fat + (size_t)cluster * 4u) & 0x0FFFFFFFu;
                if (value == 0) wr32(fat + (size_t)cluster * 4u, 0x0FFFFFFFu);
            } else {
                if (rd16(fat + (size_t)cluster * 2u) == 0)
                    wr16(fat + (size_t)cluster * 2u, 0xFFFFu);
            }
        }
    }
    test_sd_budget(-1);
    test_sd_reset_counters();
    test_sd_copy_out(base);
    fat_usage_t usage;
    CHECK_EQ(fat_get_usage(&usage), FAT_OK);
    CHECK_EQ(usage.free_clusters, 0);
    CHECK_EQ(usage.free_bytes, 0);

    CHECK_EQ(fat_write_atomic(REC_FIXED_PATH, new_data, sizeof new_data), FAT_ERR_NOSPC);
    CHECK(image_matches_disk(base, bytes));
    file_state_t state = FILE_STATE_OTHER;
    CHECK(fixture_file_state(old_data, sizeof old_data, new_data, sizeof new_data, &state));
    CHECK_EQ(state, FILE_STATE_OLD);
    /* The artificial full disk has unreachable allocated clusters, but the
       two FAT copies and free count must remain unchanged. */
    fat_integrity_t integrity = fixture_integrity(&fx);
    CHECK_EQ(integrity.fat_copy_differences, 0);
    CHECK_EQ(integrity.cross_linked_clusters, 0);
    CHECK_EQ(integrity.bad_chains, 0);
    CHECK_EQ(integrity.chain_length_errors, 0);
    (void)disk;
    free(base);
}

static void refresh_log_crc(const fat_fixture_t *fx) {
    uint8_t *header = test_sd_sector(fx->log_lba);
    wr32(header + RECOVERY_LOG_OFF_CRC, recovery_log_crc32(header, RECOVERY_LOG_OFF_CRC));
}

static void mutate_log(const fat_fixture_t *fx, mutation_t kind) {
    uint8_t *header = test_sd_sector(fx->log_lba);
    uint8_t *rec0 = header + RECOVERY_LOG_OFF_RECORDS;
    uint8_t *rec1 = rec0 + RECOVERY_LOG_RECORD_SIZE;
    switch (kind) {
    case MUT_ZERO_HEADER:
        memset(header, 0, RECOVERY_LOG_SECTOR_SIZE);
        break;
    case MUT_PARTIAL_HEADER: {
        uint8_t magic[RECOVERY_LOG_MAGIC_LEN];
        memcpy(magic, header, sizeof magic);
        memset(header, 0, RECOVERY_LOG_SECTOR_SIZE);
        memcpy(header, magic, sizeof magic);
        break;
    }
    case MUT_BAD_VERSION:
        wr16(header + RECOVERY_LOG_OFF_VERSION, RECOVERY_LOG_VERSION + 1u);
        refresh_log_crc(fx);
        break;
    case MUT_BAD_STATE:
        header[RECOVERY_LOG_OFF_STATE] = 7;
        refresh_log_crc(fx);
        break;
    case MUT_BAD_HEADER_CRC:
        wr32(header + RECOVERY_LOG_OFF_CRC, rd32(header + RECOVERY_LOG_OFF_CRC) ^ 1u);
        break;
    case MUT_COUNT_ZERO:
        wr16(header + RECOVERY_LOG_OFF_RECORD_COUNT, 0);
        refresh_log_crc(fx);
        break;
    case MUT_COUNT_LARGE:
        wr16(header + RECOVERY_LOG_OFF_RECORD_COUNT, RECOVERY_LOG_MAX_RECORDS + 1u);
        refresh_log_crc(fx);
        break;
    case MUT_TARGET_IN_LOG:
        wr32(rec0 + RECOVERY_LOG_RECORD_OFF_TARGET, fx->log_lba);
        refresh_log_crc(fx);
        break;
    case MUT_TARGET_OUT_OF_RANGE:
        wr32(rec0 + RECOVERY_LOG_RECORD_OFF_TARGET, fx->total_sectors);
        refresh_log_crc(fx);
        break;
    case MUT_DUPLICATE_TARGET:
        wr32(rec1 + RECOVERY_LOG_RECORD_OFF_TARGET, rd32(rec0 + RECOVERY_LOG_RECORD_OFF_TARGET));
        refresh_log_crc(fx);
        break;
    case MUT_BAD_PAYLOAD_CRC: {
        uint8_t *payload = test_sd_sector(fx->log_lba + 1u);
        payload[0] ^= 0xA5u;
        break;
    }
    case MUT_BAD_GEOMETRY_LOG_SECTORS:
        wr32(header + RECOVERY_LOG_OFF_LOG_SECTORS, fx->log_sectors + 1u);
        refresh_log_crc(fx);
        break;
    case MUT_BAD_GEOMETRY_MEDIA:
        wr32(header + RECOVERY_LOG_OFF_MEDIA_SECTORS, fx->total_sectors + 1u);
        refresh_log_crc(fx);
        break;
    case MUT_RESERVED_STATE_BYTE:
        header[RECOVERY_LOG_OFF_STATE + 1u] = 1;
        refresh_log_crc(fx);
        break;
    case MUT_RECORD_RESERVED:
        wr32(rec0 + RECOVERY_LOG_RECORD_OFF_RESERVED, 1);
        refresh_log_crc(fx);
        break;
    case MUT_COUNT:
    default:
        break;
    }
}

static void test_stale_and_malformed(bool fat32) {
    fat_fixture_t fx;
    memset(&fx, 0, sizeof fx);
    uint8_t old_data[REC_OLD_LEN];
    uint8_t new_data[REC_NEW_LEN];
    fill_payload(old_data, sizeof old_data, 0x41);
    fill_payload(new_data, sizeof new_data, 0x99);
    CHECK(fixture_begin(&fx, fat32, REC_LOG_SECTORS));
    size_t bytes = fixture_bytes(&fx);
    uint8_t *base = (uint8_t *)malloc(bytes);
    uint8_t *final_buf = (uint8_t *)malloc(bytes);
    uint8_t *active_snap = (uint8_t *)malloc(bytes);
    uint8_t *committed_snap = (uint8_t *)malloc(bytes);
    uint8_t *scratch = (uint8_t *)malloc(bytes);
    CHECK(base && final_buf && active_snap && committed_snap && scratch);
    if (!base || !final_buf || !active_snap || !committed_snap || !scratch) {
        free(base);
        free(final_buf);
        free(active_snap);
        free(committed_snap);
        free(scratch);
        return;
    }
    CHECK_EQ(fat_mount(), FAT_OK);
    CHECK_EQ(fat_create(REC_FIXED_PATH, old_data, sizeof old_data), FAT_OK);
    io_stats_t format_stats = {0};
    recovery_log_io_t format_io = fixture_io(&format_stats);
    CHECK_EQ(recovery_log_format(&format_io, fx.log_lba, fx.log_sectors, fx.volume_id),
             RECOVERY_LOG_OK);
    test_sd_budget(-1);
    test_sd_reset_counters();
    test_sd_copy_out(base);

    uint32_t changed[RECOVERY_LOG_MAX_RECORDS];
    uint32_t changed_count = 0;
    CHECK(fixture_build_final(&fx, base, final_buf, new_data, sizeof new_data, changed,
                              &changed_count));
    CHECK(changed_count > 0);
    CHECK(make_targets_snapshot(&fx, base, final_buf, changed, changed_count, false, active_snap));
    CHECK(
        make_targets_snapshot(&fx, base, final_buf, changed, changed_count, true, committed_snap));

    /* Stale volume identity fails closed for both ACTIVE and COMMITTED logs. */
    test_sd_copy_in(active_snap);
    io_stats_t stale_stats = {0};
    recovery_log_io_t stale_io = fixture_io(&stale_stats);
    recovery_log_io_t ro = stale_io;
    ro.write_sector = NULL;
    recovery_log_info_t info;
    CHECK_EQ(recovery_log_inspect(&ro, fx.log_lba, fx.log_sectors, fx.volume_id, &info),
             RECOVERY_LOG_OK);
    CHECK_EQ(info.state, RECOVERY_LOG_STATE_ACTIVE);
    CHECK_EQ(info.count, changed_count);
    CHECK_EQ(recovery_log_inspect(&ro, fx.log_lba, fx.log_sectors, fx.volume_id ^ 1ULL, &info),
             RECOVERY_LOG_ERR_STALE);
    CHECK_EQ(info.state, UINT8_MAX);
    CHECK_EQ(info.count, 0);
    CHECK_EQ(recovery_log_recover(&ro, fx.log_lba, fx.log_sectors, fx.volume_id, NULL),
             RECOVERY_LOG_ERR_INVALID);
    CHECK(image_matches_disk(active_snap, bytes));
    test_sd_copy_in(committed_snap);
    CHECK_EQ(recovery_log_inspect(&ro, fx.log_lba, fx.log_sectors, fx.volume_id, &info),
             RECOVERY_LOG_OK);
    CHECK_EQ(info.state, RECOVERY_LOG_STATE_COMMITTED);
    CHECK(image_matches_disk(committed_snap, bytes));
    test_sd_copy_in(active_snap);
    recovery_log_report_t stale_report;
    CHECK_EQ(recovery_log_recover(&stale_io, fx.log_lba, fx.log_sectors, fx.volume_id ^ 1ULL,
                                  &stale_report),
             RECOVERY_LOG_ERR_STALE);
    CHECK_EQ(stale_report.writes, 0);
    CHECK_EQ(stale_stats.writes, 0);
    CHECK(image_matches_disk(active_snap, bytes));
    file_state_t state = FILE_STATE_OTHER;
    CHECK(fixture_file_state(old_data, sizeof old_data, new_data, sizeof new_data, &state));
    CHECK_EQ(state, FILE_STATE_NEW);
    fat_integrity_t integrity = fixture_integrity(&fx);
    CHECK(integrity_clean(&integrity));
    io_stats_t right_stats = {0};
    recovery_log_io_t right_io = fixture_io(&right_stats);
    recovery_log_report_t right_report;
    CHECK_EQ(
        recovery_log_recover(&right_io, fx.log_lba, fx.log_sectors, fx.volume_id, &right_report),
        RECOVERY_LOG_ROLLED_BACK);
    CHECK_EQ(right_report.records_applied, changed_count);
    CHECK_EQ(right_stats.writes, changed_count + 1u);
    CHECK(images_match_outside_log(&fx, base, disk_start()));
    CHECK(fixture_file_state(old_data, sizeof old_data, new_data, sizeof new_data, &state));
    CHECK_EQ(state, FILE_STATE_OLD);
    integrity = fixture_integrity(&fx);
    CHECK(integrity_clean(&integrity));

    test_sd_copy_in(committed_snap);
    stale_stats = (io_stats_t){0};
    stale_io = fixture_io(&stale_stats);
    CHECK_EQ(recovery_log_recover(&stale_io, fx.log_lba, fx.log_sectors, fx.volume_id ^ 1ULL,
                                  &stale_report),
             RECOVERY_LOG_ERR_STALE);
    CHECK_EQ(stale_stats.writes, 0);
    CHECK(image_matches_disk(committed_snap, bytes));
    right_stats = (io_stats_t){0};
    right_io = fixture_io(&right_stats);
    CHECK_EQ(
        recovery_log_recover(&right_io, fx.log_lba, fx.log_sectors, fx.volume_id, &right_report),
        RECOVERY_LOG_KEPT_COMMITTED);
    CHECK_EQ(right_report.writes, 1);
    CHECK_EQ(right_stats.writes, 1);
    CHECK(images_match_outside_log(&fx, final_buf, disk_start()));
    CHECK(fixture_file_state(old_data, sizeof old_data, new_data, sizeof new_data, &state));
    CHECK_EQ(state, FILE_STATE_NEW);
    integrity = fixture_integrity(&fx);
    CHECK(integrity_clean(&integrity));

    /* Malformed log headers and payloads fail closed without writes. */
    for (int kind = 0; kind < (int)MUT_COUNT; kind++) {
        test_sd_copy_in(committed_snap);
        mutate_log(&fx, (mutation_t)kind);
        test_sd_copy_out(scratch);
        io_stats_t bad_stats = {0};
        recovery_log_io_t bad_io = fixture_io(&bad_stats);
        recovery_log_report_t bad_report;
        CHECK_EQ(
            recovery_log_recover(&bad_io, fx.log_lba, fx.log_sectors, fx.volume_id, &bad_report),
            RECOVERY_LOG_ERR_CORRUPT);
        CHECK_EQ(bad_report.writes, 0);
        CHECK_EQ(bad_stats.writes, 0);
        CHECK(image_matches_disk(scratch, bytes));
        bad_stats = (io_stats_t){0};
        bad_io = fixture_io(&bad_stats);
        CHECK_EQ(
            recovery_log_recover(&bad_io, fx.log_lba, fx.log_sectors, fx.volume_id, &bad_report),
            RECOVERY_LOG_ERR_CORRUPT);
        CHECK_EQ(bad_stats.writes, 0);
        CHECK(image_matches_disk(scratch, bytes));
        CHECK(images_match_outside_log(&fx, final_buf, disk_start()));
        CHECK(fixture_file_state(old_data, sizeof old_data, new_data, sizeof new_data, &state));
        CHECK_EQ(state, FILE_STATE_NEW);
        integrity = fixture_integrity(&fx);
        CHECK(integrity_clean(&integrity));
    }

    /* Corrupt log on the original image keeps the original file intact. */
    test_sd_copy_in(base);
    memset(test_sd_sector(fx.log_lba), 0, RECOVERY_LOG_SECTOR_SIZE);
    test_sd_copy_out(scratch);
    io_stats_t base_bad_stats = {0};
    recovery_log_io_t base_bad_io = fixture_io(&base_bad_stats);
    recovery_log_report_t base_bad_report;
    CHECK_EQ(recovery_log_recover(&base_bad_io, fx.log_lba, fx.log_sectors, fx.volume_id,
                                  &base_bad_report),
             RECOVERY_LOG_ERR_CORRUPT);
    CHECK_EQ(base_bad_stats.writes, 0);
    CHECK(image_matches_disk(scratch, bytes));
    CHECK(fixture_file_state(old_data, sizeof old_data, new_data, sizeof new_data, &state));
    CHECK_EQ(state, FILE_STATE_OLD);
    integrity = fixture_integrity(&fx);
    CHECK(integrity_clean(&integrity));

    free(base);
    free(final_buf);
    free(active_snap);
    free(committed_snap);
    free(scratch);
}

static void test_interrupted_recovery(bool fat32) {
    fat_fixture_t fx;
    memset(&fx, 0, sizeof fx);
    uint8_t old_data[REC_OLD_LEN];
    uint8_t new_data[REC_NEW_LEN];
    fill_payload(old_data, sizeof old_data, 0x55);
    fill_payload(new_data, sizeof new_data, 0xAA);
    CHECK(fixture_begin(&fx, fat32, REC_LOG_SECTORS));
    size_t bytes = fixture_bytes(&fx);
    uint8_t *base = (uint8_t *)malloc(bytes);
    uint8_t *final_buf = (uint8_t *)malloc(bytes);
    uint8_t *active_snap = (uint8_t *)malloc(bytes);
    uint8_t *after_fail = (uint8_t *)malloc(bytes);
    CHECK(base && final_buf && active_snap && after_fail);
    if (!base || !final_buf || !active_snap || !after_fail) {
        free(base);
        free(final_buf);
        free(active_snap);
        free(after_fail);
        return;
    }
    CHECK_EQ(fat_mount(), FAT_OK);
    CHECK_EQ(fat_create(REC_FIXED_PATH, old_data, sizeof old_data), FAT_OK);
    io_stats_t format_stats = {0};
    recovery_log_io_t format_io = fixture_io(&format_stats);
    CHECK_EQ(recovery_log_format(&format_io, fx.log_lba, fx.log_sectors, fx.volume_id),
             RECOVERY_LOG_OK);
    test_sd_budget(-1);
    test_sd_reset_counters();
    test_sd_copy_out(base);

    uint32_t changed[RECOVERY_LOG_MAX_RECORDS];
    uint32_t changed_count = 0;
    CHECK(fixture_build_final(&fx, base, final_buf, new_data, sizeof new_data, changed,
                              &changed_count));
    CHECK(changed_count >= 2);
    CHECK(make_targets_snapshot(&fx, base, final_buf, changed, changed_count, false, active_snap));

    /* Interrupt each rollback write, including the final log clear.
     * Reboot from the interrupted image, then verify a second boot is read-only. */
    for (uint32_t cut = 0; cut <= changed_count; ++cut) {
        test_sd_copy_in(active_snap);
        test_sd_budget((int)cut);
        io_stats_t fail_stats = {0};
        recovery_log_io_t fail_io = fixture_io(&fail_stats);
        recovery_log_report_t fail_report;
        CHECK_EQ(
            recovery_log_recover(&fail_io, fx.log_lba, fx.log_sectors, fx.volume_id, &fail_report),
            RECOVERY_LOG_ERR_IO);
        CHECK_EQ(fail_report.target_writes, cut);
        CHECK_EQ(fail_stats.writes, cut);
        test_sd_budget(-1);
        if (cut == 0) {
            CHECK(image_matches_disk(active_snap, bytes));
        }
        test_sd_copy_out(after_fail);
        test_sd_copy_in(after_fail);

        io_stats_t retry_stats = {0};
        recovery_log_io_t retry_io = fixture_io(&retry_stats);
        recovery_log_report_t retry_report;
        CHECK_EQ(recovery_log_recover(&retry_io, fx.log_lba, fx.log_sectors, fx.volume_id,
                                      &retry_report),
                 RECOVERY_LOG_ROLLED_BACK);
        CHECK_EQ(retry_report.records_applied, changed_count);
        CHECK_EQ(retry_stats.writes, changed_count + 1u);
        CHECK(images_match_outside_log(&fx, base, disk_start()));
        file_state_t state = FILE_STATE_OTHER;
        CHECK(fixture_file_state(old_data, sizeof old_data, new_data, sizeof new_data, &state));
        CHECK_EQ(state, FILE_STATE_OLD);
        fat_integrity_t integrity = fixture_integrity(&fx);
        CHECK(integrity_clean(&integrity));

        io_stats_t clean_stats = {0};
        recovery_log_io_t clean_io = fixture_io(&clean_stats);
        CHECK_EQ(recovery_log_recover(&clean_io, fx.log_lba, fx.log_sectors, fx.volume_id,
                                      &retry_report),
                 RECOVERY_LOG_CLEAN);
        CHECK_EQ(clean_stats.writes, 0);
    }

    free(base);
    free(final_buf);
    free(active_snap);
    free(after_fail);
}

void test_fat_recovery(void) {
    test_logged_cuts(false);
    test_logged_cuts(true);
    test_logged_bounds();
    test_full_media(false);
    test_full_media(true);
    test_stale_and_malformed(false);
    test_stale_and_malformed(true);
    test_interrupted_recovery(false);
    test_interrupted_recovery(true);
}
