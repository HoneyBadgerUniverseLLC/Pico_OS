#pragma once
/*
 * core/runstats.h — portable runtime resource measurements.
 *
 * These helpers are shared between the firmware metrics layer and the host
 * tests. Stack painting and scanning measure peak stack use on a downward
 * growing stack. Heap low-water tracking records the smallest free heap seen
 * since the last reset.
 */

#include <stdbool.h>
#include <stdint.h>

#define RUNSTATS_STACK_SENTINEL 0x5A5AA5A5u

/* Fill [low, high) with the sentinel so later stack writes can be measured. */
void runstats_stack_paint(uint32_t *low, uint32_t *high);

/* Return bytes of [low, high) from `high` down to the lowest changed word,
   or 0 when the range is untouched. */
uint32_t runstats_stack_used_bytes(const uint32_t *low, const uint32_t *high);

typedef struct {
    uint32_t min_free_bytes;
    bool sampled;
} runstats_heap_low_water_t;

void runstats_heap_reset(runstats_heap_low_water_t *water);
void runstats_heap_sample(runstats_heap_low_water_t *water, uint32_t free_bytes);
uint32_t runstats_heap_min_free_bytes(const runstats_heap_low_water_t *water);
