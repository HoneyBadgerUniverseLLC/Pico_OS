#pragma once
/*
 * core/recovery_log.h — bounded, serialized before-image recovery log.
 *
 * Prototype kept out of the firmware image until the on-disk format and
 * failure tests justify integration. The log lives in a caller-supplied
 * sector range (intended to be FAT reserved sectors on disposable images).
 *
 * A transaction stages before-images for the sectors it is about to change:
 *
 *   format -> begin -> stage... -> arm -> (apply target sectors)
 *          -> commit -> clear
 *
 * Header states:
 *   CLEAR      no transaction; payload sectors are ignored.
 *   ACTIVE     before-images are durable and target writes may have started;
 *              recovery restores every before-image and clears the log.
 *   COMMITTED  target writes completed; recovery keeps the new state and
 *              clears the log.
 *
 * Any malformed, truncated or wrong-volume header fails closed: recovery
 * returns an error without writing any sector.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RECOVERY_LOG_SECTOR_SIZE 512u
#define RECOVERY_LOG_MAGIC "HBRVLOG1"
#define RECOVERY_LOG_MAGIC_LEN 8u
#define RECOVERY_LOG_VERSION 1u
#define RECOVERY_LOG_MAX_SECTORS 64u
#define RECOVERY_LOG_MAX_RECORDS 20u

#define RECOVERY_LOG_STATE_CLEAR 0u
#define RECOVERY_LOG_STATE_ACTIVE 1u
#define RECOVERY_LOG_STATE_COMMITTED 2u

#define RECOVERY_LOG_OFF_MAGIC 0u
#define RECOVERY_LOG_OFF_VERSION 8u
#define RECOVERY_LOG_OFF_STATE 10u
#define RECOVERY_LOG_OFF_VOLUME_ID 12u
#define RECOVERY_LOG_OFF_GENERATION 20u
#define RECOVERY_LOG_OFF_LOG_LBA 24u
#define RECOVERY_LOG_OFF_LOG_SECTORS 28u
#define RECOVERY_LOG_OFF_MEDIA_SECTORS 32u
#define RECOVERY_LOG_OFF_RECORD_COUNT 36u
#define RECOVERY_LOG_OFF_RECORDS 40u
#define RECOVERY_LOG_RECORD_SIZE 12u
#define RECOVERY_LOG_RECORD_OFF_TARGET 0u
#define RECOVERY_LOG_RECORD_OFF_CRC 4u
#define RECOVERY_LOG_RECORD_OFF_RESERVED 8u
#define RECOVERY_LOG_OFF_CRC 508u

typedef enum {
    RECOVERY_LOG_OK = 0,
    RECOVERY_LOG_CLEAN,
    RECOVERY_LOG_ROLLED_BACK,
    RECOVERY_LOG_KEPT_COMMITTED,
    RECOVERY_LOG_ERR_INVALID = -1,
    RECOVERY_LOG_ERR_IO = -2,
    RECOVERY_LOG_ERR_FULL = -3,
    RECOVERY_LOG_ERR_STALE = -4,
    RECOVERY_LOG_ERR_CORRUPT = -5,
    RECOVERY_LOG_ERR_PENDING = -6,
} recovery_log_result_t;

typedef struct {
    bool (*read_sector)(void *ctx, uint32_t lba, uint8_t *buf);
    bool (*write_sector)(void *ctx, uint32_t lba, const uint8_t *buf);
    void *ctx;
    uint32_t media_sectors;
} recovery_log_io_t;

typedef struct {
    recovery_log_io_t io;
    uint32_t log_lba;
    uint32_t log_sectors;
    uint32_t generation;
    uint64_t volume_id;
    uint16_t count;
    uint32_t target_lba[RECOVERY_LOG_MAX_RECORDS];
    uint32_t data_crc[RECOVERY_LOG_MAX_RECORDS];
    bool active;
    bool armed;
    bool committed;
} recovery_log_t;

typedef struct {
    uint16_t records_applied;
    uint32_t target_writes;
    uint32_t header_writes;
    uint32_t writes;
    uint32_t generation;
} recovery_log_report_t;

uint32_t recovery_log_crc32(const uint8_t *data, size_t len);

typedef struct {
    uint8_t state;
    uint16_t count;
    uint32_t generation;
} recovery_log_info_t;

/* Read-only preflight. A writer is optional. Only use info after OK. */
recovery_log_result_t recovery_log_inspect(const recovery_log_io_t *io, uint32_t log_lba,
                                           uint32_t log_sectors, uint64_t volume_id,
                                           recovery_log_info_t *info);

/* Initialize an empty log region. Writes only the header sector. */
recovery_log_result_t recovery_log_format(const recovery_log_io_t *io, uint32_t log_lba,
                                          uint32_t log_sectors, uint64_t volume_id);

/* Start a new transaction. Refuses pending or malformed logs. */
recovery_log_result_t recovery_log_begin(recovery_log_t *log, const recovery_log_io_t *io,
                                         uint32_t log_lba, uint32_t log_sectors,
                                         uint64_t volume_id);

/* Write one before-image into the next bounded payload slot. */
recovery_log_result_t recovery_log_stage(recovery_log_t *log, uint32_t target_lba,
                                         const uint8_t data[RECOVERY_LOG_SECTOR_SIZE]);

/* Publish the ACTIVE header before modifying target sectors. */
recovery_log_result_t recovery_log_arm(recovery_log_t *log);

/* Mark all target writes complete so recovery keeps the new state. */
recovery_log_result_t recovery_log_commit(recovery_log_t *log);

/* Clear a committed log after the transaction is complete. */
recovery_log_result_t recovery_log_clear(recovery_log_t *log);

/* Recreate recovery state from on-disk bytes alone. */
recovery_log_result_t recovery_log_recover(const recovery_log_io_t *io, uint32_t log_lba,
                                           uint32_t log_sectors, uint64_t volume_id,
                                           recovery_log_report_t *report);

const char *recovery_log_result_str(recovery_log_result_t result);
