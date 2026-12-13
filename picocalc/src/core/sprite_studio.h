#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define STUDIO_SIDE 16
#define STUDIO_PIXELS 256
#define STUDIO_BYTES 272
#define STUDIO_INPUT_MAX 288

/* Legacy #/. and hexadecimal indexed-colour text. Decode transactionally.
   Exactly sixteen rows of sixteen cells; LF or CRLF, final LF optional. */
static inline bool studio_decode(const char *src, size_t size, bool legacy, uint8_t *pixels) {
    uint8_t staged[STUDIO_PIXELS];
    size_t i = 0;
    for (size_t y = 0; y < STUDIO_SIDE; ++y) {
        for (size_t x = 0; x < STUDIO_SIDE; ++x) {
            if (i == size) return false;
            char c = src[i++];
            int v = legacy ? (c == '.'   ? 0
                              : c == '#' ? 15
                                         : -1)
                           : (c >= '0' && c <= '9'   ? c - '0'
                              : c >= 'A' && c <= 'F' ? c - 'A' + 10
                              : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                                     : -1);
            if (v < 0) return false;
            staged[y * STUDIO_SIDE + x] = (uint8_t)v;
        }
        if (i == size && y == STUDIO_SIDE - 1) break;
        if (i < size && src[i] == '\r') ++i;
        if (i == size || src[i++] != '\n') return false;
    }
    if (i != size) return false;
    memcpy(pixels, staged, sizeof staged);
    return true;
}

static inline bool studio_encode(const uint8_t *pixels, char *out, size_t cap) {
    if (cap < STUDIO_BYTES + 1) return false;
    for (size_t i = 0; i < STUDIO_PIXELS; ++i)
        if (pixels[i] > 15) return false;
    for (size_t y = 0; y < STUDIO_SIDE; ++y) {
        for (size_t x = 0; x < STUDIO_SIDE; ++x)
            out[y * 17 + x] = "0123456789ABCDEF"[pixels[y * 16 + x]];
        out[y * 17 + 16] = '\n';
    }
    out[STUDIO_BYTES] = '\0';
    return true;
}
