#pragma once
/*
 * core/volume.h — common view of the SD card and RAM disk.
 *
 * The SD volume holds a FAT16/FAT32 filesystem; the RAM volume holds flat
 * named files. This module reports mount status, capacity and errors in one
 * shape and provides a bounded, cancellable cross-volume copy.
 *
 * Paths: SD paths are passed through to the FAT layer (normally absolute).
 * RAM names are flat, under RAMDISK_NAME_MAX, with no '/' or '\\'.
 * `volume_parse_path` recognizes the optional `ram:` and `sd:` prefixes.
 */

#include <stdbool.h>
#include <stdint.h>

#define VOLUME_PATH_MAX 128

typedef enum {
    VOLUME_SD = 0,
    VOLUME_RAM = 1,
    VOLUME_COUNT = 2,
} volume_id_t;

typedef enum {
    VOLUME_OK = 0,
    VOLUME_ERR_INVALID = -1,
    VOLUME_ERR_NOT_MOUNTED = -2,
    VOLUME_ERR_NOT_FOUND = -3,
    VOLUME_ERR_IO = -4,
    VOLUME_ERR_NO_SPACE = -5,
    VOLUME_ERR_TOO_LARGE = -6,
    VOLUME_ERR_EXISTS = -7,
    VOLUME_ERR_CANCELLED = -8,
    VOLUME_ERR_READ_ONLY = -9,
    VOLUME_ERR_UNSUPPORTED = -10,
} volume_result_t;

typedef struct {
    volume_id_t id;
    const char *name;
    bool mounted;
    bool writable;
    /* `usage_known` is false for SD: free space needs a full FAT scan. */
    bool usage_known;
    uint64_t capacity_bytes;
    uint64_t used_bytes;
    uint64_t free_bytes;
    volume_result_t error;
} volume_info_t;

const char *volume_name(volume_id_t id);
const char *volume_result_str(volume_result_t result);

/* Fast query: mount status, capacity, and (RAM only) used/free bytes. */
volume_result_t volume_query(volume_id_t id, volume_info_t *out);

/*
 * Split an optional volume scheme from a path. Returns true when a scheme was
 * present; with no scheme the path stays on the SD volume.
 */
bool volume_parse_path(const char *path, volume_id_t *volume, const char **rest);

typedef struct {
    bool (*cancelled)(void *ctx);
    void *cancelled_ctx;
} volume_copy_opts_t;

/*
 * Copy one file between any two volumes. The destination must not exist.
 * A RAM destination is buffered up to the file size; an SD destination is
 * streamed in 512-byte chunks. Cancellation or failure removes the partial
 * destination.
 */
volume_result_t volume_copy_file(volume_id_t src_volume, const char *src_path,
                                 volume_id_t dst_volume, const char *dst_path,
                                 const volume_copy_opts_t *opts);

/*
 * Recursively copy an SD directory tree to a new SD destination. The
 * destination must not exist and must not lie inside the source. Long names
 * are preserved, cancellation or failure removes the partial destination,
 * and the source tree is never modified. RAM -> RAM/RAM -> SD directory copy
 * is unsupported because the RAM volume is flat.
 */
volume_result_t volume_copy_tree(volume_id_t src_volume, const char *src_path,
                                 volume_id_t dst_volume, const char *dst_path,
                                 const volume_copy_opts_t *opts);

typedef struct {
    uint32_t files;
    uint64_t bytes;
} volume_check_stats_t;

/*
 * Read-only integrity walk: verify every directory listing and read every
 * file to its recorded size. Reports file/byte counts. Cancellation stops at
 * the next entry or chunk without modifying either volume.
 */
volume_result_t volume_integrity_check(volume_id_t volume, const volume_copy_opts_t *opts,
                                       volume_check_stats_t *out);
