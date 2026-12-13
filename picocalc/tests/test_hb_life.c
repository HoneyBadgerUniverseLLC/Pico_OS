#include "test_util.h"
#include "core/hb_life.h"
void test_hb_life(void) {
    uint8_t out[8] = {0};
    const uint8_t horizontal[] = {0, 14, 0, 0};
    const uint8_t vertical[] = {4, 4, 4};
    const uint8_t empty[] = {0, 0, 0};
    CHECK(hb_life_step(horizontal, 4, out) == 2);
    CHECK(out[0] == 4 && out[1] == 4);
    CHECK(hb_life_step(vertical, 3, out) == 1);
    CHECK(out[0] == 14);
    CHECK(hb_life_step(empty, 3, out) == 1);
    CHECK(out[0] == 0);
    CHECK(hb_life_step(empty, 2, out) == 0);
    CHECK(hb_life_step(NULL, 3, out) == 0);
}
