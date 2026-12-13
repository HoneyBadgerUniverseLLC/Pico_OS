#pragma once
/*
 * sprite.h — 16x16 indexed-colour sprite canvas, bounded import/export and
 * undo history. The core is I/O-free so it can be exercised on the host.
 *
 * Files:
 *   legacy  — 16 lines of 16 characters, '#' for index 1 and '.' for index 0
 *   colour  — "HBS1" header followed by 16 lines of 16 hexadecimal digits
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    SPRITE_SIDE = 16,
    SPRITE_PIXELS = SPRITE_SIDE * SPRITE_SIDE,
    SPRITE_COLOURS = 16,
    SPRITE_UNDO_DEPTH = 8,
    SPRITE_NAME_MAX = 24,
    /* "HBS1\n" plus 16 rows of 16 digits and a newline. */
    SPRITE_COLOUR_MAX = 5 + SPRITE_SIDE * (SPRITE_SIDE + 1),
    /* 16 rows of 16 characters and a newline. */
    SPRITE_LEGACY_MAX = SPRITE_SIDE * (SPRITE_SIDE + 1)
};

typedef struct {
    uint8_t pixels[SPRITE_PIXELS];
} sprite_t;

typedef struct {
    sprite_t undo[SPRITE_UNDO_DEPTH];
    int undo_count;
    sprite_t redo[SPRITE_UNDO_DEPTH];
    int redo_count;
} sprite_history_t;

void sprite_clear(sprite_t *sprite);
bool sprite_set(sprite_t *sprite, int x, int y, uint8_t colour);
uint8_t sprite_get(const sprite_t *sprite, int x, int y);
bool sprite_is_monochrome(const sprite_t *sprite);

/* Return 0 on success, -1 for invalid or incomplete documents. Parsers
   never modify `out` unless the whole document is valid. */
int sprite_import_legacy(const char *text, size_t len, sprite_t *out);
int sprite_import_colour(const char *text, size_t len, sprite_t *out);
int sprite_import(const char *text, size_t len, sprite_t *out);

/* Return the byte length written (excluding the NUL), or -1 if `cap` is
   too small. */
int sprite_export_legacy(const sprite_t *sprite, char *out, size_t cap);
int sprite_export_colour(const sprite_t *sprite, char *out, size_t cap);

/* Emit a C header for BITE SDK applications. `name` is sanitised into a
   portable identifier; `palette` holds 16 0xRRGGBB values. This never
   touches the sprite's own file. */
int sprite_export_asset(const sprite_t *sprite, const char *name,
                        const uint32_t palette[SPRITE_COLOURS], char *out, size_t cap);

void sprite_history_reset(sprite_history_t *history);

/* Call before a mutation to make the current canvas undoable. Clears redo. */
bool sprite_history_push(sprite_history_t *history, const sprite_t *sprite);
bool sprite_history_undo(sprite_history_t *history, sprite_t *sprite);
bool sprite_history_redo(sprite_history_t *history, sprite_t *sprite);
