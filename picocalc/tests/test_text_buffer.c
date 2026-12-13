#include "core/text_buffer.h"
#include "test_util.h"

void test_text_buffer(void) {
    char a[9] = "abc\nd\n", undo[9];
    text_buffer_t b = {.data = a, .other = undo, .cap = 8, .len = 6, .pos = 3};
    text_vertical(&b, 1);
    CHECK_EQ(b.pos, 5);
    text_vertical(&b, 1);
    CHECK_EQ(b.pos, 6);
    text_vertical(&b, -1);
    CHECK_EQ(b.pos, 4);
    CHECK(text_change(&b, 4, 0, "xy", 2));
    CHECK_STR_EQ(b.data, "abc\nxyd\n");
    CHECK(!text_change(&b, 6, 0, "!", 1));
    CHECK(!text_change(&b, 8, 1, NULL, 0));
    CHECK(b.dirty);
    text_reverse(&b);
    CHECK(!b.dirty);
    CHECK_EQ(b.pos, 4);
    CHECK_STR_EQ(b.data, "abc\nd\n");
    text_reverse(&b);
    CHECK_EQ(b.len, 8);
    CHECK(text_find(&b, "abc"));
    CHECK_EQ(b.pos, 0);
    CHECK(!text_find(&b, "missing"));
    CHECK(text_change(&b, 3, 1, NULL, 0));
    CHECK_STR_EQ(b.data, "abcxyd\n");
    CHECK(text_change(&b, 0, 7, NULL, 0));
    CHECK_EQ(b.len, 0);
    CHECK(!text_find(&b, "abc"));
}
