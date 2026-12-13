#pragma once
/*
 * core/clockface.h — Bounded time readouts shared by the legacy tools.
 *
 * The dashboard, clock, stopwatch and timer must render the same values the
 * same way. Each helper writes a NUL-terminated string into the caller's
 * buffer and never reads or writes past `cap`.
 */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Uptime as HH:MM:SS. Hours wrap every 24 for a clock-style readout. */
void clockface_hms(uint32_t ms, char *out, size_t cap);

/* Stopwatch reading as MM:SS.mmm. Minutes are not wrapped. */
void clockface_elapsed(uint32_t ms, char *out, size_t cap);

/* Countdown as MM:SS. */
void clockface_countdown(uint32_t seconds, char *out, size_t cap);

/* "82%" for 0..100, otherwise "n/a". Returns `out`. */
const char *clockface_battery(int percent, char *out, size_t cap);

/* "82%  00:12:34" for a compact status bar. */
void clockface_status(int percent, uint32_t ms, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
