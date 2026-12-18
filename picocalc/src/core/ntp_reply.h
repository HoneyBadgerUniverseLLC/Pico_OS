// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
static inline uint32_t ntp_reply_seconds(const uint8_t *d, size_t n, const uint8_t *token) {
    if (n < 48 || (d[0] >> 6) == 3 || (d[0] & 7) != 4 || ((d[0] >> 3) & 7) < 3 ||
        ((d[0] >> 3) & 7) > 4 || !d[1] || d[1] > 15 || memcmp(d + 24, token, 8))
        return 0;
    uint32_t stamp =
        ((uint32_t)d[40] << 24) | ((uint32_t)d[41] << 16) | ((uint32_t)d[42] << 8) | d[43];
    return stamp > 2208988800u ? stamp - 2208988800u : 0;
}
