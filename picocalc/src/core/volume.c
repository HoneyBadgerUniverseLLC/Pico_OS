/*
 * core/volume.c — common view of the SD card and RAM disk, plus copy.
 */

#include "core/volume.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/lfn.h"
#include "fat.h"
#include "ramdisk.h"

#define VOLUME_CHUNK 512u
#define VOLUME_TREE_PATH_MAX 256u

typedef struct {
    char name[LFN_MAX_CHARS + 1];
    size_t target;
    size_t seen;
    bool is_dir;
    bool found;
} _tree_entry_t;

typedef struct {
    const volume_copy_opts_t *opts;
    volume_check_stats_t *stats;
    bool cancelled;
    bool failed;
} _ram_check_state_t;

static bool _valid_ram_name(const char *name) {
    if (!name || !*name || strlen(name) >= RAMDISK_NAME_MAX) return false;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return false;
    for (const char *p = name; *p; p++) {
        if (*p == '/' || *p == '\\' || iscntrl((unsigned char)*p)) return false;
    }
    return true;
}

static volume_result_t _from_fat(fat_result_t r) {
    switch (r) {
    case FAT_OK:
        return VOLUME_OK;
    case FAT_ERR_NOTMOUNTED:
        return VOLUME_ERR_NOT_MOUNTED;
    case FAT_ERR_NOTFOUND:
        return VOLUME_ERR_NOT_FOUND;
    case FAT_ERR_NOTFILE:
        return VOLUME_ERR_INVALID;
    case FAT_ERR_EXISTS:
        return VOLUME_ERR_EXISTS;
    case FAT_ERR_NOSPC:
        return VOLUME_ERR_NO_SPACE;
    case FAT_ERR_RDONLY:
        return VOLUME_ERR_READ_ONLY;
    case FAT_ERR_NAMETOOLONG:
        return VOLUME_ERR_TOO_LARGE;
    case FAT_ERR_CANCELLED:
        return VOLUME_ERR_CANCELLED;
    case FAT_ERR_EOF:
        return VOLUME_OK;
    default:
        return VOLUME_ERR_IO;
    }
}

const char *volume_name(volume_id_t id) {
    switch (id) {
    case VOLUME_SD:
        return "SD";
    case VOLUME_RAM:
        return "RAM";
    default:
        return "?";
    }
}

const char *volume_result_str(volume_result_t result) {
    switch (result) {
    case VOLUME_OK:
        return "OK";
    case VOLUME_ERR_INVALID:
        return "invalid path or volume";
    case VOLUME_ERR_NOT_MOUNTED:
        return "volume not mounted";
    case VOLUME_ERR_NOT_FOUND:
        return "file not found";
    case VOLUME_ERR_IO:
        return "I/O error";
    case VOLUME_ERR_NO_SPACE:
        return "no space left";
    case VOLUME_ERR_TOO_LARGE:
        return "name or file too large";
    case VOLUME_ERR_EXISTS:
        return "destination exists";
    case VOLUME_ERR_CANCELLED:
        return "cancelled";
    case VOLUME_ERR_READ_ONLY:
        return "volume is read-only";
    case VOLUME_ERR_UNSUPPORTED:
        return "unsupported operation";
    case VOLUME_ERR_LIMIT:
        return "snapshot limit reached";
    default:
        return "unknown error";
    }
}

volume_result_t volume_query(volume_id_t id, volume_info_t *out) {
    if (!out) return VOLUME_ERR_INVALID;
    memset(out, 0, sizeof *out);
    out->id = id;
    out->name = volume_name(id);

    if (id == VOLUME_SD) {
        fat_usage_t usage;
        fat_result_t r = fat_geometry(&usage);
        if (r != FAT_OK) {
            out->error = _from_fat(r);
            return out->error;
        }
        out->mounted = usage.mounted;
        out->usage_known = false; /* free space needs a full FAT scan */
        out->capacity_bytes = usage.total_bytes;
#ifdef PICOOS_SD_READ_ONLY
        out->writable = false;
#else
        out->writable = true;
#endif
        return VOLUME_OK;
    }

    if (id == VOLUME_RAM) {
        if (!ramdisk_init()) {
            out->error = VOLUME_ERR_NOT_MOUNTED;
            return out->error;
        }
        uint32_t capacity = ramdisk_capacity();
        if (!capacity) {
            out->error = VOLUME_ERR_NOT_MOUNTED;
            return out->error;
        }
        out->mounted = true;
        out->writable = true;
        out->usage_known = true;
        out->capacity_bytes = capacity;
        out->used_bytes = ramdisk_used();
        out->free_bytes = out->used_bytes <= capacity ? capacity - out->used_bytes : 0;
        return VOLUME_OK;
    }

    out->error = VOLUME_ERR_INVALID;
    return out->error;
}

static bool _has_scheme(const char *path, const char *scheme, size_t len) {
    for (size_t i = 0; i < len; i++) {
        char c = path[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 'a' - 'A');
        if (c != scheme[i]) return false;
    }
    return path[len] == ':';
}

bool volume_parse_path(const char *path, volume_id_t *volume, const char **rest) {
    if (volume) *volume = VOLUME_SD;
    if (rest) *rest = path;
    if (!path) return false;
    if (_has_scheme(path, "ram", 3)) {
        if (volume) *volume = VOLUME_RAM;
        if (rest) *rest = path + 4;
        return true;
    }
    if (_has_scheme(path, "sd", 2)) {
        if (rest) *rest = path + 3;
        return true;
    }
    return false;
}

typedef struct {
    volume_id_t id;
    fat_file_t file;
    const uint8_t *ram;
    uint32_t size;
    uint32_t pos;
} _reader_t;

typedef struct {
    volume_id_t id;
    const char *path;
    bool created;
    uint8_t *ram_buf;
    uint32_t ram_len;
} _writer_t;

static volume_result_t _reader_open(_reader_t *r, volume_id_t id, const char *path) {
    memset(r, 0, sizeof *r);
    r->id = id;

    if (id == VOLUME_SD) {
        fat_result_t fr = fat_open(path, &r->file);
        if (fr != FAT_OK) return _from_fat(fr);
        r->size = r->file.size;
        return VOLUME_OK;
    }

    if (id == VOLUME_RAM) {
        if (!_valid_ram_name(path)) return VOLUME_ERR_INVALID;
        if (!ramdisk_init()) return VOLUME_ERR_NOT_MOUNTED;
        r->ram = ramdisk_get(path, &r->size);
        return r->ram ? VOLUME_OK : VOLUME_ERR_NOT_FOUND;
    }

    return VOLUME_ERR_INVALID;
}

static int32_t _reader_read(_reader_t *r, uint8_t *buf, uint32_t cap) {
    if (r->id == VOLUME_SD) {
        int32_t got = fat_read(&r->file, buf, cap);
        return got == FAT_ERR_EOF ? 0 : got;
    }

    uint32_t left = r->size - r->pos;
    uint32_t n = cap < left ? cap : left;
    if (n) memcpy(buf, r->ram + r->pos, n);
    r->pos += n;
    return (int32_t)n;
}

static volume_result_t _writer_open(_writer_t *w, volume_id_t id, const char *path, uint32_t size) {
    memset(w, 0, sizeof *w);
    w->id = id;
    w->path = path;

    if (id == VOLUME_RAM) {
        if (!_valid_ram_name(path)) return VOLUME_ERR_INVALID;
        if (!ramdisk_init()) return VOLUME_ERR_NOT_MOUNTED;
        uint32_t capacity = ramdisk_capacity();
        uint32_t existing = 0;
        if (ramdisk_get(path, &existing)) return VOLUME_ERR_EXISTS;
        if ((uint64_t)ramdisk_used() + size > capacity) return VOLUME_ERR_NO_SPACE;
        if (size) {
            w->ram_buf = (uint8_t *)malloc(size);
            if (!w->ram_buf) return VOLUME_ERR_NO_SPACE;
        }
        return VOLUME_OK;
    }

    return id == VOLUME_SD ? VOLUME_OK : VOLUME_ERR_INVALID;
}

static volume_result_t _writer_write(_writer_t *w, const uint8_t *data, uint32_t len, bool first) {
    if (w->id == VOLUME_RAM) {
        if (len) memcpy(w->ram_buf + w->ram_len, data, len);
        w->ram_len += len;
        return VOLUME_OK;
    }

    fat_result_t r = first ? fat_create(w->path, data, len) : fat_append(w->path, data, len);
    if (r != FAT_OK) return _from_fat(r);
    w->created = true;
    return VOLUME_OK;
}

static volume_result_t _writer_finish(_writer_t *w) {
    if (w->id != VOLUME_RAM) return VOLUME_OK;

    bool ok = ramdisk_write(w->path, w->ram_buf, w->ram_len);
    free(w->ram_buf);
    w->ram_buf = NULL;
    return ok ? VOLUME_OK : VOLUME_ERR_NO_SPACE;
}

static void _writer_abort(_writer_t *w) {
    if (w->id == VOLUME_RAM) {
        free(w->ram_buf);
        w->ram_buf = NULL;
        return;
    }
    if (w->created) (void)fat_unlink(w->path);
}

static bool _cancelled(const volume_copy_opts_t *opts) {
    return opts && opts->cancelled && opts->cancelled(opts->cancelled_ctx);
}

volume_result_t volume_copy_file(volume_id_t src_volume, const char *src_path,
                                 volume_id_t dst_volume, const char *dst_path,
                                 const volume_copy_opts_t *opts) {
    if (!src_path || !*src_path || !dst_path || !*dst_path) return VOLUME_ERR_INVALID;
    if (src_volume >= VOLUME_COUNT || dst_volume >= VOLUME_COUNT) return VOLUME_ERR_INVALID;
    if (src_volume == dst_volume && strcmp(src_path, dst_path) == 0) return VOLUME_ERR_INVALID;

    _reader_t reader;
    volume_result_t result = _reader_open(&reader, src_volume, src_path);
    if (result != VOLUME_OK) return result;

    _writer_t writer;
    result = _writer_open(&writer, dst_volume, dst_path, reader.size);
    if (result != VOLUME_OK) return result;

    uint8_t chunk[VOLUME_CHUNK];
    uint32_t remaining = reader.size;
    bool first = true;
    while (remaining > 0) {
        if (_cancelled(opts)) {
            _writer_abort(&writer);
            return VOLUME_ERR_CANCELLED;
        }

        uint32_t want = remaining < sizeof chunk ? remaining : (uint32_t)sizeof chunk;
        int32_t got = _reader_read(&reader, chunk, want);
        if (got <= 0) {
            _writer_abort(&writer);
            return got < 0 ? _from_fat((fat_result_t)got) : VOLUME_ERR_IO;
        }

        result = _writer_write(&writer, chunk, (uint32_t)got, first);
        if (result != VOLUME_OK) {
            _writer_abort(&writer);
            return result;
        }
        first = false;
        remaining -= (uint32_t)got;
    }

    if (reader.size == 0) {
        static const uint8_t empty = 0;
        result = _writer_write(&writer, &empty, 0, true);
        if (result != VOLUME_OK) {
            _writer_abort(&writer);
            return result;
        }
    }

    result = _writer_finish(&writer);
    if (result != VOLUME_OK) _writer_abort(&writer);
    return result;
}

static void _tree_collect_cb(const char *short_name, const char *long_name, uint32_t size,
                             bool is_dir, void *ctx) {
    (void)size;
    _tree_entry_t *entry = (_tree_entry_t *)ctx;
    if (!short_name || !*short_name) return;
    if (strcmp(short_name, ".") == 0 || strcmp(short_name, "..") == 0) return;
    if (entry->seen == entry->target) {
        const char *name = (long_name && *long_name) ? long_name : short_name;
        size_t len = strlen(name);
        if (len > LFN_MAX_CHARS) len = LFN_MAX_CHARS;
        memcpy(entry->name, name, len);
        entry->name[len] = '\0';
        entry->is_dir = is_dir;
        entry->found = true;
    }
    entry->seen++;
}

static volume_result_t _sd_entry_at(const char *dir_path, size_t index, _tree_entry_t *entry) {
    entry->target = index;
    entry->seen = 0;
    entry->is_dir = false;
    entry->found = false;
    entry->name[0] = '\0';
    fat_result_t r = fat_ls_ex(dir_path, _tree_collect_cb, entry);
    if (r != FAT_OK) return _from_fat(r);
    return VOLUME_OK;
}

static bool _sd_join(char *out, size_t cap, const char *dir, const char *name) {
    int n;
    if (strcmp(dir, "/") == 0) n = snprintf(out, cap, "/%s", name);
    else
        n = snprintf(out, cap, "%s/%s", dir, name);
    return n >= 0 && (size_t)n < cap;
}

static bool _is_inside(const char *path, const char *root) {
    size_t len = strlen(root);
    while (len > 1 && root[len - 1] == '/')
        len--;
    if (strncmp(path, root, len) != 0) return false;
    return path[len] == '\0' || path[len] == '/';
}

static volume_result_t _remove_tree_sd(const char *path, _tree_entry_t *entry) {
    fat_result_t dr = fat_is_dir(path);
    if (dr == FAT_ERR_NOTFOUND) return VOLUME_OK;
    if (dr != FAT_OK) return _from_fat(fat_unlink(path));

    for (;;) {
        volume_result_t vr = _sd_entry_at(path, 0, entry);
        if (vr != VOLUME_OK) return vr;
        if (!entry->found) break;
        char child[VOLUME_TREE_PATH_MAX];
        if (!_sd_join(child, sizeof child, path, entry->name)) return VOLUME_ERR_TOO_LARGE;
        if (entry->is_dir) {
            vr = _remove_tree_sd(child, entry);
            if (vr != VOLUME_OK) return vr;
        } else {
            fat_result_t r = fat_unlink(child);
            if (r != FAT_OK) return _from_fat(r);
        }
    }
    return _from_fat(fat_unlink(path));
}

static volume_result_t _copy_tree_sd(const char *src_dir, const char *dst_dir,
                                     const volume_copy_opts_t *opts, _tree_entry_t *entry) {
    for (size_t index = 0;; index++) {
        if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;
        volume_result_t vr = _sd_entry_at(src_dir, index, entry);
        if (vr != VOLUME_OK) return vr;
        if (!entry->found) break;

        char child_src[VOLUME_TREE_PATH_MAX];
        char child_dst[VOLUME_TREE_PATH_MAX];
        if (!_sd_join(child_src, sizeof child_src, src_dir, entry->name) ||
            !_sd_join(child_dst, sizeof child_dst, dst_dir, entry->name))
            return VOLUME_ERR_TOO_LARGE;
        bool is_dir = entry->is_dir;
        if (is_dir) {
            fat_result_t r = fat_mkdir(child_dst);
            if (r != FAT_OK) return _from_fat(r);
            vr = _copy_tree_sd(child_src, child_dst, opts, entry);
        } else {
            vr = volume_copy_file(VOLUME_SD, child_src, VOLUME_SD, child_dst, opts);
        }
        if (vr != VOLUME_OK) return vr;
    }
    return VOLUME_OK;
}

volume_result_t volume_copy_tree(volume_id_t src_volume, const char *src_path,
                                 volume_id_t dst_volume, const char *dst_path,
                                 const volume_copy_opts_t *opts) {
    if (!src_path || !*src_path || !dst_path || !*dst_path) return VOLUME_ERR_INVALID;
    if (src_volume >= VOLUME_COUNT || dst_volume >= VOLUME_COUNT) return VOLUME_ERR_INVALID;
    if (src_volume != VOLUME_SD || dst_volume != VOLUME_SD) return VOLUME_ERR_UNSUPPORTED;
    if (strcmp(src_path, dst_path) == 0 || _is_inside(dst_path, src_path))
        return VOLUME_ERR_INVALID;

    fat_result_t sr = fat_is_dir(src_path);
    if (sr != FAT_OK) return _from_fat(sr);
    if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;

    _tree_entry_t *entry = (_tree_entry_t *)malloc(sizeof *entry);
    if (!entry) return VOLUME_ERR_NO_SPACE;

    fat_result_t dr = fat_mkdir(dst_path);
    if (dr != FAT_OK) {
        free(entry);
        return _from_fat(dr);
    }

    volume_result_t result = _copy_tree_sd(src_path, dst_path, opts, entry);
    if (result != VOLUME_OK) (void)_remove_tree_sd(dst_path, entry);
    free(entry);
    return result;
}

static volume_result_t _check_tree_sd(const char *dir_path, const volume_copy_opts_t *opts,
                                      _tree_entry_t *entry, uint8_t *chunk,
                                      volume_check_stats_t *stats, unsigned depth) {
    /* Bound recursive stack use even for cyclic directory entries. */
    if (depth > 16u) return VOLUME_ERR_LIMIT;
    for (size_t index = 0;; index++) {
        if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;
        volume_result_t vr = _sd_entry_at(dir_path, index, entry);
        if (vr != VOLUME_OK) return vr;
        if (!entry->found) break;

        char child[VOLUME_TREE_PATH_MAX];
        if (!_sd_join(child, sizeof child, dir_path, entry->name)) return VOLUME_ERR_TOO_LARGE;
        bool is_dir = entry->is_dir;
        if (is_dir) {
            vr = _check_tree_sd(child, opts, entry, chunk, stats, depth + 1u);
            if (vr != VOLUME_OK) return vr;
            continue;
        }

        fat_file_t file;
        fat_result_t fr = fat_open(child, &file);
        if (fr != FAT_OK) return _from_fat(fr);
        uint32_t remaining = file.size;
        while (remaining > 0) {
            if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;
            uint32_t want = remaining < VOLUME_CHUNK ? remaining : VOLUME_CHUNK;
            int32_t got = fat_read(&file, chunk, want);
            if (got <= 0 || (uint32_t)got > want) return VOLUME_ERR_IO;
            remaining -= (uint32_t)got;
        }
        stats->files++;
        stats->bytes += file.size;
    }
    return VOLUME_OK;
}

static void _ram_check_cb(const char *name, uint32_t size, void *ctx) {
    _ram_check_state_t *state = (_ram_check_state_t *)ctx;
    if (state->cancelled || state->failed) return;
    if (_cancelled(state->opts)) {
        state->cancelled = true;
        return;
    }
    uint32_t actual = 0;
    const uint8_t *data = ramdisk_get(name, &actual);
    if ((!data && size != 0) || actual != size) {
        state->failed = true;
        return;
    }
    state->stats->files++;
    state->stats->bytes += size;
}

volume_result_t volume_integrity_check(volume_id_t volume, const volume_copy_opts_t *opts,
                                       volume_check_stats_t *out) {
    volume_check_stats_t stats = {0};
    if (volume >= VOLUME_COUNT) return VOLUME_ERR_INVALID;
    if (out) *out = stats;

    if (volume == VOLUME_RAM) {
        if (!ramdisk_init()) return VOLUME_ERR_NOT_MOUNTED;
        _ram_check_state_t state = {opts, &stats, false, false};
        ramdisk_list(_ram_check_cb, &state);
        if (out) *out = stats;
        if (state.cancelled) return VOLUME_ERR_CANCELLED;
        if (state.failed) return VOLUME_ERR_IO;
        return VOLUME_OK;
    }

    _tree_entry_t *entry = (_tree_entry_t *)malloc(sizeof *entry);
    uint8_t *chunk = (uint8_t *)malloc(VOLUME_CHUNK);
    if (!entry || !chunk) {
        free(entry);
        free(chunk);
        return VOLUME_ERR_NO_SPACE;
    }
    volume_result_t result = _check_tree_sd("/", opts, entry, chunk, &stats, 0);
    free(chunk);
    free(entry);
    if (out) *out = stats;
    return result;
}

static bool _sd_path_exists(const char *path) {
    fat_file_t file;
    if (fat_open(path, &file) == FAT_OK) return true;
    return fat_is_dir(path) == FAT_OK;
}

static volume_result_t _sd_compare_files(const char *a_path, const char *b_path,
                                         const volume_copy_opts_t *opts) {
    fat_file_t a;
    fat_file_t b;
    fat_result_t ra = fat_open(a_path, &a);
    if (ra != FAT_OK) return _from_fat(ra);
    fat_result_t rb = fat_open(b_path, &b);
    if (rb != FAT_OK) return _from_fat(rb);
    if (a.size != b.size) return VOLUME_ERR_IO;

    uint8_t chunk_a[256];
    uint8_t chunk_b[256];
    uint32_t remaining = a.size;
    while (remaining > 0) {
        if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;
        uint32_t want = remaining < sizeof chunk_a ? remaining : (uint32_t)sizeof chunk_a;
        int32_t na = fat_read(&a, chunk_a, want);
        int32_t nb = fat_read(&b, chunk_b, want);
        if (na != (int32_t)want || nb != (int32_t)want) return VOLUME_ERR_IO;
        if (memcmp(chunk_a, chunk_b, want) != 0) return VOLUME_ERR_IO;
        remaining -= want;
    }
    return VOLUME_OK;
}

volume_result_t volume_trash(volume_id_t volume, const char *path, const volume_copy_opts_t *opts,
                             char *trash_name, size_t trash_name_cap) {
    if (!path || !*path) return VOLUME_ERR_INVALID;
    if (volume >= VOLUME_COUNT) return VOLUME_ERR_INVALID;
    if (volume != VOLUME_SD) return VOLUME_ERR_UNSUPPORTED;
    if (path[0] != '/' || _is_inside(path, "/TRASH")) return VOLUME_ERR_INVALID;
    if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;

    if (fat_is_dir(path) == FAT_OK) return VOLUME_ERR_UNSUPPORTED;
    fat_file_t source;
    fat_result_t sr = fat_open(path, &source);
    if (sr != FAT_OK) return _from_fat(sr);

    fat_result_t dr = fat_mkdir("/TRASH");
    if (dr != FAT_OK && dr != FAT_ERR_EXISTS) return _from_fat(dr);
    if (fat_is_dir("/TRASH") != FAT_OK) return VOLUME_ERR_IO;

    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (!*base || strcmp(base, ".") == 0 || strcmp(base, "..") == 0) return VOLUME_ERR_INVALID;

    char chosen[LFN_MAX_CHARS + 8];
    char trash_path[VOLUME_TREE_PATH_MAX];
    bool found = false;
    for (unsigned suffix = 0; suffix < 100; suffix++) {
        int n = suffix == 0 ? snprintf(chosen, sizeof chosen, "%s", base)
                            : snprintf(chosen, sizeof chosen, "%s~%u", base, suffix);
        if (n < 0 || (size_t)n >= sizeof chosen) return VOLUME_ERR_TOO_LARGE;
        if (trash_name && trash_name_cap && strlen(chosen) >= trash_name_cap)
            return VOLUME_ERR_TOO_LARGE;
        int pn = snprintf(trash_path, sizeof trash_path, "/TRASH/%s", chosen);
        if (pn < 0 || (size_t)pn >= sizeof trash_path) return VOLUME_ERR_TOO_LARGE;
        if (!_sd_path_exists(trash_path)) {
            found = true;
            break;
        }
    }
    if (!found) return VOLUME_ERR_EXISTS;

    volume_result_t vr = volume_copy_file(VOLUME_SD, path, VOLUME_SD, trash_path, opts);
    if (vr != VOLUME_OK) return vr;

    vr = _sd_compare_files(path, trash_path, opts);
    if (vr != VOLUME_OK) {
        (void)fat_unlink(trash_path);
        return vr;
    }

    fat_result_t ur = fat_unlink(path);
    if (ur != FAT_OK) {
        (void)fat_unlink(trash_path);
        return _from_fat(ur);
    }
    if (trash_name && trash_name_cap) snprintf(trash_name, trash_name_cap, "%s", chosen);
    return VOLUME_OK;
}

volume_result_t volume_restore(volume_id_t volume, const char *trash_name, const char *destination,
                               const volume_copy_opts_t *opts) {
    if (volume >= VOLUME_COUNT) return VOLUME_ERR_INVALID;
    if (volume != VOLUME_SD) return VOLUME_ERR_UNSUPPORTED;
    if (!trash_name || !*trash_name || !destination || !*destination) return VOLUME_ERR_INVALID;
    if (strchr(trash_name, '/') || strchr(trash_name, '\\') || strcmp(trash_name, ".") == 0 ||
        strcmp(trash_name, "..") == 0)
        return VOLUME_ERR_INVALID;
    if (destination[0] != '/' || _is_inside(destination, "/TRASH")) return VOLUME_ERR_INVALID;

    char trash_path[VOLUME_TREE_PATH_MAX];
    int pn = snprintf(trash_path, sizeof trash_path, "/TRASH/%s", trash_name);
    if (pn < 0 || (size_t)pn >= sizeof trash_path) return VOLUME_ERR_TOO_LARGE;
    if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;

    fat_file_t source;
    fat_result_t sr = fat_open(trash_path, &source);
    if (sr != FAT_OK) return _from_fat(sr);

    volume_result_t vr = volume_copy_file(VOLUME_SD, trash_path, VOLUME_SD, destination, opts);
    if (vr != VOLUME_OK) return vr;

    vr = _sd_compare_files(trash_path, destination, opts);
    if (vr != VOLUME_OK) {
        (void)fat_unlink(destination);
        return vr;
    }

    fat_result_t ur = fat_unlink(trash_path);
    if (ur != FAT_OK) {
        (void)fat_unlink(destination);
        return _from_fat(ur);
    }
    return VOLUME_OK;
}

/* ------------------------------------------------------------------
 * User document snapshots
 * ------------------------------------------------------------------ */

typedef struct {
    uint16_t ids[VOLUME_SNAPSHOT_LIMIT];
    uint32_t sizes[VOLUME_SNAPSHOT_LIMIT];
    size_t count;
    bool overflow;
} _snapshot_list_t;

static bool _ascii_ci_equal(const char *a, const char *b, size_t len) {
    for (size_t i = 0; i < len; i++) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 'a' - 'A');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 'a' - 'A');
        if (ca != cb) return false;
    }
    return true;
}

static bool _is_inside_ci(const char *path, const char *root) {
    size_t len = strlen(root);
    while (len > 1 && root[len - 1] == '/')
        len--;
    if (strlen(path) < len || !_ascii_ci_equal(path, root, len)) return false;
    return path[len] == '\0' || path[len] == '/';
}

static bool _valid_snapshot_doc_path(const char *path) {
    if (!path || path[0] != '/' || path[1] == '\0') return false;
    if (_is_inside_ci(path, VOLUME_SNAPSHOT_DIR)) return false;

    const char *p = path + 1;
    while (*p) {
        const char *start = p;
        while (*p && *p != '/')
            p++;
        size_t len = (size_t)(p - start);
        if (len == 0) return false;
        if ((len == 1 && start[0] == '.') || (len == 2 && start[0] == '.' && start[1] == '.'))
            return false;
        if (*p == '/') {
            p++;
            if (*p == '\0' || *p == '/') return false;
        }
    }
    return true;
}

static bool _snapshot_dir_path(const char *doc_path, char *out, size_t cap) {
    int n = snprintf(out, cap, "%s%s", VOLUME_SNAPSHOT_DIR, doc_path);
    return n > 0 && (size_t)n < cap;
}

static bool _snapshot_file_path(const char *dir_path, uint16_t id, char *out, size_t cap) {
    if (id == 0 || id > 9999u) return false;
    int n = snprintf(out, cap, "%s/%04u.SNP", dir_path, (unsigned)id);
    return n > 0 && (size_t)n < cap;
}

static volume_result_t _ensure_sd_dirs(const char *dir_path) {
    char partial[VOLUME_TREE_PATH_MAX];
    size_t len = strlen(dir_path);
    if (len == 0 || len >= sizeof partial || dir_path[0] != '/') return VOLUME_ERR_INVALID;
    for (size_t i = 1; i <= len; i++) {
        if (i != len && dir_path[i] != '/') continue;
        memcpy(partial, dir_path, i);
        partial[i] = '\0';
        fat_result_t r = fat_is_dir(partial);
        if (r == FAT_OK) continue;
        if (r == FAT_ERR_NOTFILE) return VOLUME_ERR_EXISTS;
        if (r != FAT_ERR_NOTFOUND) return _from_fat(r);
        r = fat_mkdir(partial);
        if (r != FAT_OK) return _from_fat(r);
    }
    return VOLUME_OK;
}

static bool _snapshot_id_from_name(const char *name, uint16_t *id) {
    if (!name || strlen(name) != 8 || name[4] != '.' || name[5] != 'S' || name[6] != 'N' ||
        name[7] != 'P')
        return false;
    unsigned value = 0;
    for (int i = 0; i < 4; i++) {
        if (name[i] < '0' || name[i] > '9') return false;
        value = value * 10u + (unsigned)(name[i] - '0');
    }
    if (value == 0 || value > 9999u) return false;
    *id = (uint16_t)value;
    return true;
}

static void _snapshot_list_cb(const char *short_name, const char *long_name, uint32_t size,
                              bool is_dir, void *ctx) {
    (void)long_name;
    _snapshot_list_t *list = (_snapshot_list_t *)ctx;
    if (is_dir) return;
    uint16_t id = 0;
    if (!_snapshot_id_from_name(short_name, &id)) return;
    if (list->count >= VOLUME_SNAPSHOT_LIMIT) {
        list->overflow = true;
        return;
    }
    list->ids[list->count] = id;
    list->sizes[list->count] = size;
    list->count++;
}

static void _snapshot_sort(_snapshot_list_t *list) {
    for (size_t i = 1; i < list->count; i++) {
        uint16_t id = list->ids[i];
        uint32_t size = list->sizes[i];
        size_t j = i;
        while (j > 0 && list->ids[j - 1] > id) {
            list->ids[j] = list->ids[j - 1];
            list->sizes[j] = list->sizes[j - 1];
            j--;
        }
        list->ids[j] = id;
        list->sizes[j] = size;
    }
}

static volume_result_t _snapshot_scan(const char *dir_path, _snapshot_list_t *list) {
    memset(list, 0, sizeof *list);
    fat_result_t r = fat_ls_ex(dir_path, _snapshot_list_cb, list);
    if (r == FAT_ERR_NOTFOUND) return VOLUME_OK;
    if (r == FAT_ERR_NOTFILE) return VOLUME_ERR_INVALID;
    if (r != FAT_OK) return _from_fat(r);
    _snapshot_sort(list);
    return VOLUME_OK;
}

volume_result_t volume_snapshot_save(volume_id_t volume, const char *path,
                                     const volume_copy_opts_t *opts, uint16_t *id_out,
                                     uint32_t *size_out) {
    if (id_out) *id_out = 0;
    if (size_out) *size_out = 0;
    if (volume >= VOLUME_COUNT) return VOLUME_ERR_INVALID;
    if (volume != VOLUME_SD) return VOLUME_ERR_UNSUPPORTED;
    if (!_valid_snapshot_doc_path(path)) return VOLUME_ERR_INVALID;
    if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;

    if (fat_is_dir(path) == FAT_OK) return VOLUME_ERR_UNSUPPORTED;
    fat_file_t source;
    fat_result_t sr = fat_open(path, &source);
    if (sr != FAT_OK) return _from_fat(sr);

    char dir_path[VOLUME_TREE_PATH_MAX];
    if (!_snapshot_dir_path(path, dir_path, sizeof dir_path)) return VOLUME_ERR_TOO_LARGE;

    _snapshot_list_t list;
    volume_result_t vr = _snapshot_scan(dir_path, &list);
    if (vr != VOLUME_OK) return vr;
    if (list.overflow || list.count >= VOLUME_SNAPSHOT_LIMIT) return VOLUME_ERR_LIMIT;

    uint16_t next = 1;
    if (list.count) next = (uint16_t)(list.ids[list.count - 1] + 1u);
    if (next == 0 || next > 9999u) return VOLUME_ERR_LIMIT;

    char snap_path[VOLUME_TREE_PATH_MAX];
    if (!_snapshot_file_path(dir_path, next, snap_path, sizeof snap_path))
        return VOLUME_ERR_TOO_LARGE;

    vr = _ensure_sd_dirs(dir_path);
    if (vr != VOLUME_OK) return vr;
    if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;

    vr = volume_copy_file(VOLUME_SD, path, VOLUME_SD, snap_path, opts);
    if (vr != VOLUME_OK) return vr;
    vr = _sd_compare_files(path, snap_path, opts);
    if (vr != VOLUME_OK) {
        (void)fat_unlink(snap_path);
        return vr;
    }
    if (id_out) *id_out = next;
    if (size_out) *size_out = source.size;
    return VOLUME_OK;
}

volume_result_t volume_snapshot_list(volume_id_t volume, const char *path,
                                     const volume_copy_opts_t *opts, volume_snapshot_info_t *out,
                                     size_t cap, size_t *count_out) {
    if (count_out) *count_out = 0;
    if (volume >= VOLUME_COUNT) return VOLUME_ERR_INVALID;
    if (volume != VOLUME_SD) return VOLUME_ERR_UNSUPPORTED;
    if (!_valid_snapshot_doc_path(path)) return VOLUME_ERR_INVALID;
    if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;

    char dir_path[VOLUME_TREE_PATH_MAX];
    if (!_snapshot_dir_path(path, dir_path, sizeof dir_path)) return VOLUME_ERR_TOO_LARGE;
    _snapshot_list_t list;
    volume_result_t vr = _snapshot_scan(dir_path, &list);
    if (vr != VOLUME_OK) return vr;
    if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;
    if (count_out) *count_out = list.count;

    size_t take = 0;
    if (out && cap > 0) {
        take = list.count < cap ? list.count : cap;
        for (size_t i = 0; i < take; i++) {
            out[i].id = list.ids[i];
            out[i].size = list.sizes[i];
        }
    }
    if (list.overflow) return VOLUME_ERR_LIMIT;
    if (out && cap < list.count) return VOLUME_ERR_TOO_LARGE;
    return VOLUME_OK;
}

volume_result_t volume_snapshot_restore(volume_id_t volume, const char *path, uint16_t id,
                                        const char *destination, const volume_copy_opts_t *opts) {
    if (volume >= VOLUME_COUNT) return VOLUME_ERR_INVALID;
    if (volume != VOLUME_SD) return VOLUME_ERR_UNSUPPORTED;
    if (!_valid_snapshot_doc_path(path) || !_valid_snapshot_doc_path(destination))
        return VOLUME_ERR_INVALID;
    if (id == 0 || id > 9999u) return VOLUME_ERR_INVALID;
    if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;

    char dir_path[VOLUME_TREE_PATH_MAX];
    char snap_path[VOLUME_TREE_PATH_MAX];
    if (!_snapshot_dir_path(path, dir_path, sizeof dir_path) ||
        !_snapshot_file_path(dir_path, id, snap_path, sizeof snap_path))
        return VOLUME_ERR_TOO_LARGE;

    fat_file_t snapshot;
    fat_result_t sr = fat_open(snap_path, &snapshot);
    if (sr != FAT_OK) return _from_fat(sr);
    if (fat_is_dir(destination) == FAT_OK) return VOLUME_ERR_EXISTS;

    volume_result_t vr = volume_copy_file(VOLUME_SD, snap_path, VOLUME_SD, destination, opts);
    if (vr != VOLUME_OK) return vr;
    vr = _sd_compare_files(snap_path, destination, opts);
    if (vr != VOLUME_OK) {
        (void)fat_unlink(destination);
        return vr;
    }
    return VOLUME_OK;
}

volume_result_t volume_snapshot_delete(volume_id_t volume, const char *path, uint16_t id,
                                       const volume_copy_opts_t *opts) {
    if (volume >= VOLUME_COUNT) return VOLUME_ERR_INVALID;
    if (volume != VOLUME_SD) return VOLUME_ERR_UNSUPPORTED;
    if (!_valid_snapshot_doc_path(path)) return VOLUME_ERR_INVALID;
    if (id == 0 || id > 9999u) return VOLUME_ERR_INVALID;
    if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;

    char dir_path[VOLUME_TREE_PATH_MAX];
    char snap_path[VOLUME_TREE_PATH_MAX];
    if (!_snapshot_dir_path(path, dir_path, sizeof dir_path) ||
        !_snapshot_file_path(dir_path, id, snap_path, sizeof snap_path))
        return VOLUME_ERR_TOO_LARGE;

    if (fat_is_dir(snap_path) == FAT_OK) return VOLUME_ERR_INVALID;
    fat_file_t snapshot;
    fat_result_t sr = fat_open(snap_path, &snapshot);
    if (sr != FAT_OK) return _from_fat(sr);
    if (_cancelled(opts)) return VOLUME_ERR_CANCELLED;
    return _from_fat(fat_unlink(snap_path));
}
