#include "core/sprite.h"
#include "test_util.h"

#include <string.h>

static size_t build_legacy(char *out, char newline) {
    size_t pos = 0;
    for (int y = 0; y < SPRITE_SIDE; y++) {
        for (int x = 0; x < SPRITE_SIDE; x++) {
            out[pos++] = ((x + y) % 3 == 0) ? '#' : '.';
        }
        if (newline == '\r') out[pos++] = '\r';
        out[pos++] = '\n';
    }
    out[pos] = '\0';
    return pos;
}

static size_t build_colour(char *out) {
    static const char hex[] = "0123456789ABCDEF";
    memcpy(out, "HBS1\n", 5);
    size_t pos = 5;
    for (int y = 0; y < SPRITE_SIDE; y++) {
        for (int x = 0; x < SPRITE_SIDE; x++) {
            out[pos++] = hex[(x + y) & 15];
        }
        out[pos++] = '\n';
    }
    out[pos] = '\0';
    return pos;
}

void test_sprite(void) {
    sprite_t sprite;
    sprite_clear(&sprite);
    CHECK(sprite_is_monochrome(&sprite));
    CHECK(sprite_set(&sprite, 0, 0, 1));
    CHECK_EQ(sprite_get(&sprite, 0, 0), 1);
    CHECK(!sprite_set(&sprite, -1, 0, 1));
    CHECK(!sprite_set(&sprite, SPRITE_SIDE, 0, 1));
    CHECK(!sprite_set(&sprite, 0, SPRITE_SIDE, 1));
    CHECK_EQ(sprite_get(&sprite, -1, 0), 0);
    CHECK(sprite_set(&sprite, 1, 0, 0x1F));
    CHECK_EQ(sprite_get(&sprite, 1, 0), 15);
    CHECK(!sprite_is_monochrome(&sprite));
    sprite_clear(&sprite);
    CHECK_EQ(sprite_get(&sprite, 1, 0), 0);

    /* Legacy monochrome import and export. */
    char legacy[SPRITE_LEGACY_MAX + 2];
    size_t legacy_len = build_legacy(legacy, '\n');
    CHECK_EQ(legacy_len, SPRITE_LEGACY_MAX);
    CHECK_EQ(sprite_import_legacy(legacy, legacy_len, &sprite), 0);
    CHECK_EQ(sprite_get(&sprite, 0, 0), 1);
    CHECK_EQ(sprite_get(&sprite, 1, 0), 0);
    CHECK_EQ(sprite_get(&sprite, 3, 3), 1);
    CHECK(sprite_is_monochrome(&sprite));

    char exported[SPRITE_COLOUR_MAX + 2];
    int written = sprite_export_legacy(&sprite, exported, sizeof exported);
    CHECK_EQ(written, SPRITE_LEGACY_MAX);
    CHECK_STR_EQ(exported, legacy);
    CHECK_EQ(sprite_export_legacy(&sprite, exported, SPRITE_LEGACY_MAX), -1);

    /* CRLF files import and normalise on export. */
    char crlf[SPRITE_LEGACY_MAX + SPRITE_SIDE + 2];
    size_t crlf_len = build_legacy(crlf, '\r');
    CHECK_EQ(sprite_import_legacy(crlf, crlf_len, &sprite), 0);
    CHECK_EQ(sprite_export_legacy(&sprite, exported, sizeof exported), SPRITE_LEGACY_MAX);
    CHECK_STR_EQ(exported, legacy);

    /* Reject incomplete, oversized and malformed legacy files. */
    CHECK_EQ(sprite_import_legacy(legacy, legacy_len - 2, &sprite), -1);
    CHECK_EQ(sprite_import_legacy(legacy, legacy_len - (SPRITE_SIDE + 1), &sprite), -1);
    char broken[SPRITE_COLOUR_MAX + 2];
    memcpy(broken, legacy, legacy_len + 1);
    broken[0] = 'x';
    CHECK_EQ(sprite_import_legacy(broken, legacy_len, &sprite), -1);
    memcpy(broken, legacy, legacy_len);
    broken[SPRITE_SIDE - 1] = '\n';
    CHECK_EQ(sprite_import_legacy(broken, legacy_len, &sprite), -1);
    CHECK_EQ(sprite_import_legacy("", 0, &sprite), -1);

    /* Indexed colour import and export. */
    char colour[SPRITE_COLOUR_MAX + 2];
    size_t colour_len = build_colour(colour);
    CHECK_EQ(colour_len, SPRITE_COLOUR_MAX);
    CHECK_EQ(sprite_import_colour(colour, colour_len, &sprite), 0);
    CHECK_EQ(sprite_get(&sprite, 0, 0), 0);
    CHECK_EQ(sprite_get(&sprite, 1, 0), 1);
    CHECK_EQ(sprite_get(&sprite, 15, 15), 14);
    written = sprite_export_colour(&sprite, exported, sizeof exported);
    CHECK_EQ(written, SPRITE_COLOUR_MAX);
    CHECK_STR_EQ(exported, colour);
    CHECK_EQ(sprite_export_colour(&sprite, exported, SPRITE_COLOUR_MAX), -1);

    char lower[SPRITE_COLOUR_MAX + 2];
    memcpy(lower, colour, colour_len + 1);
    for (size_t i = 5; i < colour_len; i++) {
        if (lower[i] >= 'A' && lower[i] <= 'F') lower[i] = (char)(lower[i] - 'A' + 'a');
    }
    CHECK_EQ(sprite_import_colour(lower, colour_len, &sprite), 0);
    CHECK_EQ(sprite_get(&sprite, 15, 15), 14);

    CHECK_EQ(sprite_import_colour(legacy, legacy_len, &sprite), -1);
    memcpy(broken, colour, colour_len + 1);
    broken[0] = 'X';
    CHECK_EQ(sprite_import_colour(broken, colour_len, &sprite), -1);
    memcpy(broken, colour, colour_len + 1);
    broken[SPRITE_SIDE] = 'g';
    CHECK_EQ(sprite_import_colour(broken, colour_len, &sprite), -1);
    CHECK_EQ(sprite_import_colour(colour, colour_len - (SPRITE_SIDE + 1), &sprite), -1);

    /* Format detection. */
    CHECK_EQ(sprite_import(colour, colour_len, &sprite), 0);
    CHECK_EQ(sprite_get(&sprite, 1, 0), 1);
    CHECK_EQ(sprite_import(legacy, legacy_len, &sprite), 0);
    CHECK_EQ(sprite_get(&sprite, 3, 3), 1);

    /* BITE C asset export is generated text and leaves the canvas alone. */
    static const uint32_t palette[SPRITE_COLOURS] = {0x000000, 0xFFFFFF, 0x112233, 0x445566};
    sprite_t before = sprite;
    char asset[4096];
    written = sprite_export_asset(&sprite, "my-sprite.h", palette, asset, sizeof asset);
    CHECK(written > 0);
    CHECK_EQ(written, (int)strlen(asset));
    CHECK(strstr(asset, "#define MY_SPRITE_WIDTH 16") != NULL);
    CHECK(strstr(asset, "#define MY_SPRITE_HEIGHT 16") != NULL);
    CHECK(strstr(asset, "static const uint32_t MY_SPRITE_PALETTE[16]") != NULL);
    CHECK(strstr(asset, "0x112233") != NULL);
    CHECK(strstr(asset, "static const uint8_t MY_SPRITE_PIXELS[256]") != NULL);
    CHECK(memcmp(&sprite, &before, sizeof sprite) == 0);
    CHECK_EQ(sprite_export_asset(&sprite, "my-sprite.h", palette, asset, 32), -1);
    written = sprite_export_asset(&sprite, "/tmp/9ball.bmp", palette, asset, sizeof asset);
    CHECK(written > 0);
    CHECK(strstr(asset, "#define _9BALL_WIDTH 16") != NULL);
    written = sprite_export_asset(&sprite, "", palette, asset, sizeof asset);
    CHECK(written > 0);
    CHECK(strstr(asset, "#define SPRITE_WIDTH 16") != NULL);
    written = sprite_export_asset(&sprite, NULL, palette, asset, sizeof asset);
    CHECK(written > 0);
    CHECK(strstr(asset, "#define SPRITE_WIDTH 16") != NULL);

    /* Undo and redo, including a bounded depth. */
    sprite_history_t history;
    sprite_history_reset(&history);
    sprite_clear(&sprite);
    CHECK(sprite_history_push(&history, &sprite));
    sprite_set(&sprite, 0, 0, 3);
    CHECK(sprite_history_undo(&history, &sprite));
    CHECK_EQ(sprite_get(&sprite, 0, 0), 0);
    CHECK(sprite_history_redo(&history, &sprite));
    CHECK_EQ(sprite_get(&sprite, 0, 0), 3);
    CHECK(sprite_history_undo(&history, &sprite));
    CHECK(sprite_history_push(&history, &sprite));
    CHECK(!sprite_history_redo(&history, &sprite));

    sprite_history_reset(&history);
    for (int i = 0; i < SPRITE_UNDO_DEPTH + 1; i++) {
        sprite_clear(&sprite);
        sprite_set(&sprite, 0, 0, (uint8_t)(i + 1));
        CHECK(sprite_history_push(&history, &sprite));
    }
    CHECK_EQ(history.undo_count, SPRITE_UNDO_DEPTH);
    int undone = 0;
    while (sprite_history_undo(&history, &sprite))
        undone++;
    CHECK_EQ(undone, SPRITE_UNDO_DEPTH);
    CHECK(!sprite_history_undo(&history, &sprite));
    int redone = 0;
    while (sprite_history_redo(&history, &sprite))
        redone++;
    CHECK_EQ(redone, SPRITE_UNDO_DEPTH);
}
