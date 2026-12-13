#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* Host-test stubs for the few Pico SDK services used by syscall.h. */
typedef uint64_t absolute_time_t;
static inline absolute_time_t get_absolute_time(void) {
    return 0;
}
static inline uint32_t to_ms_since_boot(absolute_time_t t) {
    (void)t;
    return 0;
}
static inline uint32_t time_us_32(void) {
    return 0;
}
static inline void sleep_ms(uint32_t ms) {
    (void)ms;
}
static inline void sleep_us(uint64_t us) {
    (void)us;
}
static inline int getchar_timeout_us(uint32_t us) {
    (void)us;
    return -1;
}
#define PICO_ERROR_TIMEOUT (-1)
