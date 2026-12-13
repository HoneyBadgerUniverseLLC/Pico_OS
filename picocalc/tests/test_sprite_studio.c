#include "core/sprite_studio.h"
#include "test_util.h"

void test_sprite_studio(void) {
    uint8_t pixels[STUDIO_PIXELS], decoded[STUDIO_PIXELS];
    char text[STUDIO_INPUT_MAX + 1], legacy[STUDIO_INPUT_MAX + 1];
    for (size_t i = 0; i < STUDIO_PIXELS; ++i)
        pixels[i] = (uint8_t)(i % 16);
    CHECK(studio_encode(pixels, text, sizeof text));
    CHECK_EQ(strlen(text), STUDIO_BYTES);
    CHECK(studio_decode(text, STUDIO_BYTES, false, decoded));
    CHECK(memcmp(pixels, decoded, sizeof pixels) == 0);
    CHECK(!studio_decode(text, STUDIO_BYTES - 2, false, decoded));
    CHECK(memcmp(pixels, decoded, sizeof pixels) == 0);
    CHECK(studio_decode(text, STUDIO_BYTES - 1, false, decoded));
    CHECK(!studio_encode(pixels, text, STUDIO_BYTES));
    size_t pos = 0;
    for (size_t y = 0; y < 16; ++y) {
        for (size_t x = 0; x < 16; ++x)
            legacy[pos++] = x == y ? '#' : '.';
        legacy[pos++] = '\r';
        legacy[pos++] = '\n';
    }
    CHECK_EQ(pos, STUDIO_INPUT_MAX);
    CHECK(studio_decode(legacy, pos, true, decoded));
    CHECK_EQ(decoded[0], 15);
    CHECK_EQ(decoded[1], 0);
    CHECK_EQ(decoded[255], 15);
    legacy[0] = 'X';
    CHECK(!studio_decode(legacy, pos, true, decoded));
    CHECK_EQ(decoded[0], 15);
    legacy[0] = '#';
    CHECK(!studio_decode(legacy, pos, false, decoded));
    CHECK(!studio_decode(legacy, pos - 3, true, decoded));
    pixels[0] = 16;
    CHECK(!studio_encode(pixels, text, sizeof text));
}
