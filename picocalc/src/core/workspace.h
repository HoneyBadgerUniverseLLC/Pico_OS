#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "core/sha256.h"

typedef struct {
    size_t len;
    char data[257];
} clipboard_t;
extern clipboard_t system_clip;

static inline bool clip_store(clipboard_t *clip, const char *text, size_t len) {
    if (len >= sizeof clip->data) return false;
    memset(clip, 0, sizeof *clip);
    if (len) memcpy(clip->data, text, len);
    clip->len = len;
    return true;
}

/* A paste into a command line never submits a command. */
static inline bool clip_insert(const clipboard_t *clip, char *line, size_t cap, size_t len,
                               size_t at) {
    if (at > len || len >= cap || clip->len >= cap - len) return false;
    memmove(line + at + clip->len, line + at, len - at);
    for (size_t i = 0; i < clip->len; ++i) {
        unsigned char c = clip->data[i];
        line[at + i] = c >= 32 && c < 127 ? (char)c : ' ';
    }
    line[len + clip->len] = 0;
    return true;
}

static inline bool palette_match(const char *name, const char *query) {
    if (!*query) return true;
    for (; *name; ++name) {
        size_t i = 0;
        while (query[i] && name[i]) {
            char c = query[i];
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
            if (name[i] != c) break;
            ++i;
        }
        if (!query[i]) return true;
    }
    return false;
}

static inline uint8_t idle_level(uint8_t current, bool low) {
    uint8_t target = low ? 16 : 48;
    return current < target ? current : target;
}

/* One checksummed editor checkpoint. A clean record has no document bytes. */
typedef struct {
    uint8_t digest[32];
    char magic[8];
    uint32_t pos;
    uint8_t dirty, crlf;
    char path[256];
    char text[];
} checkpoint_t;

static inline void checkpoint_hash(const checkpoint_t *r, size_t size, uint8_t digest[32]) {
    sha256_ctx_t ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, (const uint8_t *)r + 32, size - 32);
    sha256_final(&ctx, digest);
}

/* NULL indicates an intact record. Never parse variable fields before
   validating the size, format and digest. */
static inline const char *checkpoint_error(const checkpoint_t *r, size_t size, size_t cap) {
    if (size < sizeof *r) return "Session header incomplete";
    if (size - sizeof *r > cap) return "Session exceeds editor capacity";
    if (memcmp(r->magic, "PICOED1", 8) != 0) return "Unknown session format";
    uint8_t digest[32];
    checkpoint_hash(r, size, digest);
    if (memcmp(digest, r->digest, 32) != 0) return "Session checksum mismatch";
    if (r->dirty > 1 || r->crlf > 1) return "Invalid session flags";
    if (r->path[0] != '/' || !r->path[1] || !memchr(r->path, 0, sizeof r->path))
        return "Invalid document path";
    size_t n = size - sizeof *r;
    if (r->pos > cap || (r->dirty && r->pos > n)) return "Invalid cursor position";
    if (!r->dirty && n) return "Unexpected draft data";
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = r->text[i];
        if (c != 9 && c != 10 && (c < 32 || c > 126)) return "Invalid draft text";
    }
    return NULL;
}

static inline bool checkpoint_valid(const checkpoint_t *r, size_t size, size_t cap) {
    return checkpoint_error(r, size, cap) == NULL;
}
