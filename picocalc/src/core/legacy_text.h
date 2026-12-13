#pragma once
/* Complete, bounded reads for legacy text records. Never treat an I/O
   failure or an oversized file as an empty collection. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "fat.h"

enum { LEGACY_TEXT_ERROR = -1, LEGACY_TEXT_TOO_LARGE = -2, LEGACY_TEXT_BINARY = -3 };

/* cap includes the terminating NUL. Only a missing file is an empty list. */
static inline int legacy_text_read(const char *path, char *buf, size_t cap) {
    if (cap == 0) return LEGACY_TEXT_ERROR;
    buf[0] = '\0';
    fat_file_t file;
    fat_result_t r = fat_open(path, &file);
    if (r == FAT_ERR_NOTFOUND) return 0;
    if (r != FAT_OK) return LEGACY_TEXT_ERROR;
    if (file.size >= cap) return LEGACY_TEXT_TOO_LARGE;
    if (file.size == 0) return 0;
    int32_t n = fat_read(&file, buf, file.size);
    if (n < 0 || (uint32_t)n != file.size) return LEGACY_TEXT_ERROR;
    if (memchr(buf, '\0', (size_t)n)) return LEGACY_TEXT_BINARY;
    buf[n] = '\0';
    return (int)n;
}
