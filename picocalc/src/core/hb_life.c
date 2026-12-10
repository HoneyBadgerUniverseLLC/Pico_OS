#include "hb_life.h"
size_t hb_life_step(const uint8_t *in, size_t n, uint8_t *out) {
    if (!in || !out || n < 3 || n > 10) return 0;
    for (size_t y = 1; y + 1 < n; ++y) {
        uint8_t result = 0;
        for (int x = 0; x < 8; ++x) {
            unsigned count = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    int nx = x + dx;
                    if ((dx || dy) && nx >= 0 && nx < 8)
                        count += (in[(size_t)((int)y + dy)] >> nx) & 1u;
                }
            if (count == 3 || (count == 2 && ((in[y] >> x) & 1u))) result |= (uint8_t)(1u << x);
        }
        out[y - 1] = result;
    }
    return n - 2;
}
