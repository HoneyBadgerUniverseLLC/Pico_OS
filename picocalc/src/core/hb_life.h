#ifndef HB_LIFE_H
#define HB_LIFE_H
#include <stddef.h>
#include <stdint.h>
/* Packed 8-column Conway stripe; first and last rows are input halos.
 * Caller supplies non-overlapping arrays. Return output length or zero. */
size_t hb_life_step(const uint8_t *in, size_t n, uint8_t *out);
#endif
