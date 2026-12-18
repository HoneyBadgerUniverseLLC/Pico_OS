/*
 * test_runstats.c — stack high-water and heap low-water bookkeeping.
 */
#include "core/runstats.h"
#include "test_util.h"

#include <stdint.h>
#include <string.h>

static void test_stack_watermark(void) {
    uint32_t stack[64];
    for (size_t i = 0; i < 64; i++)
        stack[i] = 0xDEADBEEFu;

    CHECK_EQ(runstats_stack_used_bytes(stack, stack + 64), 64u * sizeof(uint32_t));

    memset(stack, 0, sizeof stack);
    runstats_stack_paint(stack, stack + 64);
    for (size_t i = 0; i < 64; i++)
        CHECK_EQ(stack[i], RUNSTATS_STACK_SENTINEL);
    CHECK_EQ(runstats_stack_used_bytes(stack, stack + 64), 0);

    stack[0] = 0;
    CHECK_EQ(runstats_stack_used_bytes(stack, stack + 64), 64u * sizeof(uint32_t));

    runstats_stack_paint(stack, stack + 64);
    stack[10] = 0x1234;
    CHECK_EQ(runstats_stack_used_bytes(stack, stack + 64), 54u * sizeof(uint32_t));

    runstats_stack_paint(stack, stack + 64);
    stack[63] = 0;
    CHECK_EQ(runstats_stack_used_bytes(stack, stack + 64), sizeof(uint32_t));

    CHECK_EQ(runstats_stack_used_bytes(NULL, stack + 64), 0);
    CHECK_EQ(runstats_stack_used_bytes(stack, NULL), 0);
    CHECK_EQ(runstats_stack_used_bytes(stack + 8, stack + 8), 0);
    runstats_stack_paint(NULL, NULL);
}

static void test_heap_low_water(void) {
    runstats_heap_low_water_t water;
    runstats_heap_reset(&water);
    CHECK_EQ(runstats_heap_min_free_bytes(&water), 0);

    runstats_heap_sample(&water, 9000);
    CHECK_EQ(runstats_heap_min_free_bytes(&water), 9000);
    runstats_heap_sample(&water, 12000);
    CHECK_EQ(runstats_heap_min_free_bytes(&water), 9000);
    runstats_heap_sample(&water, 4000);
    CHECK_EQ(runstats_heap_min_free_bytes(&water), 4000);
    runstats_heap_sample(&water, 0);
    CHECK_EQ(runstats_heap_min_free_bytes(&water), 0);
    runstats_heap_sample(&water, 7000);
    CHECK_EQ(runstats_heap_min_free_bytes(&water), 0);

    runstats_heap_reset(&water);
    runstats_heap_sample(&water, 7000);
    CHECK_EQ(runstats_heap_min_free_bytes(&water), 7000);

    runstats_heap_reset(NULL);
    runstats_heap_sample(NULL, 1);
    CHECK_EQ(runstats_heap_min_free_bytes(NULL), 0);
}

void test_runstats(void) {
    test_stack_watermark();
    test_heap_low_water();
}
