#include "core/runstats.h"

#include <stddef.h>

void runstats_stack_paint(uint32_t *low, uint32_t *high) {
    if (!low || !high) return;
    while (low < high)
        *low++ = RUNSTATS_STACK_SENTINEL;
}

uint32_t runstats_stack_used_bytes(const uint32_t *low, const uint32_t *high) {
    if (!low || !high || low >= high) return 0;
    const uint32_t *cursor = low;
    while (cursor < high && *cursor == RUNSTATS_STACK_SENTINEL)
        cursor++;
    if (cursor == high) return 0;
    return (uint32_t)((size_t)(high - cursor) * sizeof *cursor);
}

void runstats_heap_reset(runstats_heap_low_water_t *water) {
    if (!water) return;
    water->min_free_bytes = 0;
    water->sampled = false;
}

void runstats_heap_sample(runstats_heap_low_water_t *water, uint32_t free_bytes) {
    if (!water) return;
    if (!water->sampled || free_bytes < water->min_free_bytes) {
        water->min_free_bytes = free_bytes;
        water->sampled = true;
    }
}

uint32_t runstats_heap_min_free_bytes(const runstats_heap_low_water_t *water) {
    if (!water || !water->sampled) return 0;
    return water->min_free_bytes;
}
