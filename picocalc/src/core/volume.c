/*
 * core/volume.c — common view of the SD card and RAM disk, plus copy.
 */

#include "core/volume.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "fat.h"
#include "ramdisk.h"

#define VOLUME_CHUNK 512u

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
