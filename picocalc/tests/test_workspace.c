#include "core/workspace.h"
#include "test_util.h"
#include <stdlib.h>

void test_workspace(void) {
    clipboard_t clip = {0};
    char line[9] = "ab";
    CHECK(clip_store(&clip, "x\ny\r", 4));
    CHECK(clip_insert(&clip, line, sizeof line, 2, 1));
    CHECK_STR_EQ(line, "ax y b");
    CHECK(!clip_insert(&clip, line, sizeof line, 6, 1));
    CHECK_STR_EQ(line, "ax y b");
    CHECK(!clip_store(&clip, line, 257));
    CHECK_EQ(clip.len, 4);
    CHECK(clip_store(&clip, NULL, 0));
    CHECK_EQ(clip.len, 0);
    CHECK(palette_match("backlight", "KLi"));
    CHECK(palette_match("quit", "q"));
    CHECK(!palette_match("edit", "editor"));
    CHECK_EQ(idle_level(0, false), 0);
    CHECK_EQ(idle_level(20, false), 20);
    CHECK_EQ(idle_level(255, true), 16);
    CHECK_EQ(idle_level(128, false), 48);
    size_t n = sizeof(checkpoint_t) + 4;
    checkpoint_t *r = calloc(1, n);
    CHECK(r != NULL);
    if (!r) return;
    memcpy(r->magic, "PICOED1", 8);
    strcpy(r->path, "/TEST.TXT");
    r->dirty = 1;
    r->pos = 4;
    memcpy(r->text, "test", 4);
    checkpoint_hash(r, n, r->digest);
    CHECK(checkpoint_valid(r, n, 4));
    CHECK(!checkpoint_valid(r, n - 1, 4));
    CHECK(!checkpoint_valid(r, n, 3));
    r->text[0] = 'X';
    CHECK(!checkpoint_valid(r, n, 4));
    CHECK_STR_EQ(checkpoint_error(r, n, 4), "Session checksum mismatch");
    CHECK_STR_EQ(checkpoint_error(r, n, 3), "Session exceeds editor capacity");
    CHECK_STR_EQ(checkpoint_error(r, 0, 4), "Session header incomplete");
    r->pos = 5;
    checkpoint_hash(r, n, r->digest);
    CHECK(!checkpoint_valid(r, n, 8));
    CHECK_STR_EQ(checkpoint_error(r, n, 8), "Invalid cursor position");
    r->dirty = 0;
    checkpoint_hash(r, sizeof *r, r->digest);
    CHECK(checkpoint_valid(r, sizeof *r, 8));
    CHECK(!checkpoint_valid(r, n, 8));
    free(r);
}
