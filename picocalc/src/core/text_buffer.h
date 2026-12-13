#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* Caller supplies two capacity+1 byte areas. Keep one reversible edit. */
typedef struct {
    char *data, *other;
    size_t cap, pos, len, other_pos, other_len;
    bool dirty, other_dirty, reversible, overwrite;
} text_buffer_t;

static inline size_t text_start(const text_buffer_t *b, size_t p) {
    while (p && b->data[p - 1] != '\n')
        --p;
    return p;
}

static inline size_t text_end(const text_buffer_t *b, size_t p) {
    while (p < b->len && b->data[p] != '\n')
        ++p;
    return p;
}

static inline void text_vertical(text_buffer_t *b, int dir) {
    size_t start = text_start(b, b->pos), col = b->pos - start;
    if (dir < 0) {
        if (!start) return;
        start = text_start(b, start - 1);
    } else {
        start = text_end(b, start);
        if (start == b->len) return;
        ++start;
    }
    size_t end = text_end(b, start);
    b->pos = start + col < end ? start + col : end;
}

static inline bool text_change(text_buffer_t *b, size_t at, size_t remove, const char *insert,
                               size_t n) {
    if (at > b->len || remove > b->len - at || n > b->cap - (b->len - remove)) return false;
    memcpy(b->other, b->data, b->len + 1);
    b->other_pos = b->pos;
    b->other_len = b->len;
    b->other_dirty = b->dirty;
    b->reversible = true;
    memmove(b->data + at + n, b->data + at + remove, b->len - at - remove + 1);
    if (n) memcpy(b->data + at, insert, n);
    b->len = b->len - remove + n;
    b->pos = at + n;
    b->dirty = true;
    return true;
}

static inline void text_reverse(text_buffer_t *b) {
    if (!b->reversible) return;
    char *data = b->data;
    size_t pos = b->pos, len = b->len;
    bool dirty = b->dirty;
    b->data = b->other;
    b->pos = b->other_pos;
    b->len = b->other_len;
    b->dirty = b->other_dirty;
    b->other = data;
    b->other_pos = pos;
    b->other_len = len;
    b->other_dirty = dirty;
}

static inline bool text_find(text_buffer_t *b, const char *term) {
    if (!*term) return false;
    char *match = b->pos < b->len ? strstr(b->data + b->pos + 1, term) : NULL;
    if (!match) match = strstr(b->data, term);
    if (!match) return false;
    b->pos = (size_t)(match - b->data);
    return true;
}
