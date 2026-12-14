/*
 * core/sprite.c — indexed 16x16 sprite canvas, import/export and undo.
 */
#include "core/sprite.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const char *data;
    size_t len;
} sprite_line_t;

static bool next_line(const char **cursor, const char *end, sprite_line_t *line) {
    if (*cursor >= end) return false;
    const char *nl = (const char *)memchr(*cursor, '\n', (size_t)(end - *cursor));
    const char *stop = nl ? nl : end;
    line->data = *cursor;
    line->len = (size_t)(stop - *cursor);
    while (line->len > 0 && line->data[line->len - 1] == '\r')
        line->len--;
    *cursor = nl ? nl + 1 : end;
    return true;
}

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

void sprite_clear(sprite_t *sprite) {
    if (sprite) memset(sprite->pixels, 0, sizeof sprite->pixels);
}

bool sprite_set(sprite_t *sprite, int x, int y, uint8_t colour) {
    if (!sprite || x < 0 || x >= SPRITE_SIDE || y < 0 || y >= SPRITE_SIDE) return false;
    sprite->pixels[y * SPRITE_SIDE + x] = (uint8_t)(colour & 0x0F);
    return true;
}

uint8_t sprite_get(const sprite_t *sprite, int x, int y) {
    if (!sprite || x < 0 || x >= SPRITE_SIDE || y < 0 || y >= SPRITE_SIDE) return 0;
    return sprite->pixels[y * SPRITE_SIDE + x];
}

bool sprite_is_monochrome(const sprite_t *sprite) {
    if (!sprite) return false;
    for (int i = 0; i < SPRITE_PIXELS; i++) {
        if (sprite->pixels[i] > 1) return false;
    }
    return true;
}

int sprite_import_legacy(const char *text, size_t len, sprite_t *out) {
    if (!text || !out || len == 0) return -1;

    sprite_t parsed;
    memset(&parsed, 0, sizeof parsed);
    const char *cursor = text;
    const char *end = text + len;
    sprite_line_t line;
    int row = 0;
    while (next_line(&cursor, end, &line)) {
        if (row >= SPRITE_SIDE || line.len != SPRITE_SIDE) return -1;
        for (int x = 0; x < SPRITE_SIDE; x++) {
            char c = line.data[x];
            if (c == '#') parsed.pixels[row * SPRITE_SIDE + x] = 1;
            else if (c != '.')
                return -1;
        }
        row++;
    }
    if (row != SPRITE_SIDE) return -1;
    *out = parsed;
    return 0;
}

int sprite_import_colour(const char *text, size_t len, sprite_t *out) {
    if (!text || !out || len == 0) return -1;

    sprite_t parsed;
    memset(&parsed, 0, sizeof parsed);
    const char *cursor = text;
    const char *end = text + len;
    sprite_line_t line;
    if (!next_line(&cursor, end, &line) || line.len != 4 || memcmp(line.data, "HBS1", 4) != 0)
        return -1;

    int row = 0;
    while (next_line(&cursor, end, &line)) {
        if (row >= SPRITE_SIDE || line.len != SPRITE_SIDE) return -1;
        for (int x = 0; x < SPRITE_SIDE; x++) {
            int value = hex_value(line.data[x]);
            if (value < 0) return -1;
            parsed.pixels[row * SPRITE_SIDE + x] = (uint8_t)value;
        }
        row++;
    }
    if (row != SPRITE_SIDE) return -1;
    *out = parsed;
    return 0;
}

int sprite_import(const char *text, size_t len, sprite_t *out) {
    if (!text || !out || len < 4) return -1;
    if (memcmp(text, "HBS1", 4) == 0) return sprite_import_colour(text, len, out);
    return sprite_import_legacy(text, len, out);
}

int sprite_export_legacy(const sprite_t *sprite, char *out, size_t cap) {
    if (!sprite || !out || cap < SPRITE_LEGACY_MAX + 1) return -1;

    size_t pos = 0;
    for (int y = 0; y < SPRITE_SIDE; y++) {
        for (int x = 0; x < SPRITE_SIDE; x++) {
            out[pos++] = sprite->pixels[y * SPRITE_SIDE + x] ? '#' : '.';
        }
        out[pos++] = '\n';
    }
    out[pos] = '\0';
    return (int)pos;
}

int sprite_export_colour(const sprite_t *sprite, char *out, size_t cap) {
    static const char hex[] = "0123456789ABCDEF";
    if (!sprite || !out || cap < SPRITE_COLOUR_MAX + 1) return -1;

    memcpy(out, "HBS1\n", 5);
    size_t pos = 5;
    for (int y = 0; y < SPRITE_SIDE; y++) {
        for (int x = 0; x < SPRITE_SIDE; x++) {
            out[pos++] = hex[sprite->pixels[y * SPRITE_SIDE + x] & 0x0F];
        }
        out[pos++] = '\n';
    }
    out[pos] = '\0';
    return (int)pos;
}

static void asset_identifier(const char *name, char *out, size_t cap) {
    if (!out || cap == 0) return;
    const char *base = name ? name : "";
    const char *slash = strrchr(base, '/');
    if (slash) base = slash + 1;
    const char *dot = strrchr(base, '.');
    size_t base_len = dot ? (size_t)(dot - base) : strlen(base);

    size_t n = 0;
    for (size_t i = 0; i < base_len && n + 1 < cap; i++) {
        unsigned char c = (unsigned char)base[i];
        if (isalnum(c) || c == '_') {
            char upper = (char)toupper(c);
            if (n == 0 && upper >= '0' && upper <= '9') out[n++] = '_';
            if (n + 1 < cap) out[n++] = upper;
        } else if (n > 0 && out[n - 1] != '_') {
            out[n++] = '_';
        }
    }
    while (n > 0 && out[n - 1] == '_')
        n--;
    if (n == 0) {
        const char *fallback = "SPRITE";
        for (n = 0; fallback[n] && n + 1 < cap; n++)
            out[n] = fallback[n];
    }
    out[n] = '\0';
}

static bool emit(char *out, size_t cap, size_t *pos, const char *fmt, ...) {
    if (*pos >= cap) return false;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out + *pos, cap - *pos, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap - *pos) return false;
    *pos += (size_t)n;
    return true;
}

int sprite_export_asset(const sprite_t *sprite, const char *name,
                        const uint32_t palette[SPRITE_COLOURS], char *out, size_t cap) {
    if (!sprite || !palette || !out || cap == 0) return -1;

    char id[SPRITE_NAME_MAX + 1];
    asset_identifier(name, id, sizeof id);

    size_t pos = 0;
    if (!emit(out, cap, &pos,
              "/* Generated by Satchel/OS sprite studio. */\n"
              "#include <stdint.h>\n\n"
              "#define %s_WIDTH %d\n"
              "#define %s_HEIGHT %d\n\n"
              "static const uint32_t %s_PALETTE[%d] = {\n",
              id, SPRITE_SIDE, id, SPRITE_SIDE, id, SPRITE_COLOURS))
        return -1;
    for (int i = 0; i < SPRITE_COLOURS; i++) {
        if (!emit(out, cap, &pos, "    0x%06lX%s", (unsigned long)(palette[i] & 0xFFFFFF),
                  (i + 1) % 4 == 0 ? ",\n" : ", "))
            return -1;
    }
    if (!emit(out, cap, &pos, "};\n\nstatic const uint8_t %s_PIXELS[%d] = {\n", id, SPRITE_PIXELS))
        return -1;
    for (int i = 0; i < SPRITE_PIXELS; i++) {
        if (!emit(out, cap, &pos, "0x%02X%s", sprite->pixels[i] & 0x0F,
                  (i + 1) % 8 == 0 ? ",\n" : ", "))
            return -1;
    }
    if (!emit(out, cap, &pos, "};\n")) return -1;
    return (int)pos;
}

void sprite_history_reset(sprite_history_t *history) {
    if (!history) return;
    history->undo_count = 0;
    history->redo_count = 0;
}

static void push_frame(sprite_t *frames, int *count, const sprite_t *sprite) {
    if (*count == SPRITE_UNDO_DEPTH) {
        memmove(frames, frames + 1, sizeof(frames[0]) * (SPRITE_UNDO_DEPTH - 1));
        (*count)--;
    }
    frames[(*count)++] = *sprite;
}

bool sprite_history_push(sprite_history_t *history, const sprite_t *sprite) {
    if (!history || !sprite) return false;
    push_frame(history->undo, &history->undo_count, sprite);
    history->redo_count = 0;
    return true;
}

bool sprite_history_undo(sprite_history_t *history, sprite_t *sprite) {
    if (!history || !sprite || history->undo_count == 0) return false;
    push_frame(history->redo, &history->redo_count, sprite);
    *sprite = history->undo[--history->undo_count];
    return true;
}

bool sprite_history_redo(sprite_history_t *history, sprite_t *sprite) {
    if (!history || !sprite || history->redo_count == 0) return false;
    push_frame(history->undo, &history->undo_count, sprite);
    *sprite = history->redo[--history->redo_count];
    return true;
}
