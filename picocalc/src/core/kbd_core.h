#pragma once
/*
 * core/kbd_core.h — portable PicoCalc keyboard state machine.
 *
 * kbd.c owns the I2C1 transport: writing the register selector, waiting for
 * the controller and reading the two-byte key state. This module owns the
 * hardware-independent behavior: event decoding, Ctrl tracking, edge
 * detection, bounded transport retries, bus-recovery throttling and software
 * key repeat. Host tests drive it with a fault-injecting read/recover double.
 */

#include <stdbool.h>
#include <stdint.h>

#include "kbd.h"

/* Raw controller values, see picocalc_hw.h for the wire registers. */
#define KBD_CORE_REG_BAT 0x0Bu
#define KBD_CORE_REG_LCD_BKLT 0x85u
#define KBD_CORE_REG_KBD_BKLT 0x8Au
#define KBD_CORE_STAT_PRESSED 1u
#define KBD_CORE_CTRL_HELD 0x7E02u
#define KBD_CORE_CTRL_RELEASE 0x7E03u
#define KBD_CORE_KEY_CTRL 0xA5u
#define KBD_CORE_KEY_ESC 0xB1u
#define KBD_CORE_KEY_BREAK 0xD0u

/* Read attempts per poll before the bus is considered faulted. */
#define KBD_CORE_READ_ATTEMPTS 2
/* Minimum gap between controller resets, including battery-read failures. */
#define KBD_CORE_RECOVER_INTERVAL_MS 250u
/* Software auto-repeat after the initial press. */
#define KBD_CORE_REPEAT_DELAY_MS 500u
#define KBD_CORE_REPEAT_RATE_MS 100u
/*
 * A repeat requires the controller to have confirmed the same key within
 * this window. A lost release event, a dead controller or a long gap between
 * polls therefore stops repeating instead of typing forever.
 */
#define KBD_CORE_HOLD_TIMEOUT_MS 300u

/* Returns 0 and a raw register value on success, negative on transport error. */
typedef int (*kbd_read_fn)(void *ctx, uint16_t *raw);
typedef int (*kbd_read_battery_fn)(void *ctx, uint16_t *raw);
typedef int (*kbd_write_reg_fn)(void *ctx, uint8_t reg, uint8_t value);
/* Re-initializes the bus and returns true when the controller answered. */
typedef bool (*kbd_recover_fn)(void *ctx);

typedef struct {
    kbd_read_fn read;
    kbd_read_battery_fn read_battery;
    kbd_write_reg_fn write_reg;
    kbd_recover_fn recover;
    void *ctx;
} kbd_io_t;

typedef struct {
    int ctrl_held;
    int last_key;
    uint32_t last_press_ms;
    uint32_t last_repeat_ms;
    uint32_t last_held_ms;
    uint32_t last_recover_ms;
    /* Consecutive failed polls; cleared by a successful read. */
    uint32_t failed_polls;
    uint32_t recoveries;
    /* Cooked key held across a controller reset, or -1 when none. */
    int resync_key;
    bool key_consumed;
    bool recovered;
    bool controller_ok;
} kbd_state_t;

/* Clear all protocol and health state (boot, or a full controller reset). */
void kbd_core_reset(kbd_state_t *s);

/* Clear Ctrl/edge/repeat tracking but keep counters and health. */
void kbd_core_reset_input(kbd_state_t *s);

/*
 * Begin a controller reset. Remembers the key that was held (if any) so the
 * first matching report after recovery is not delivered a second time.
 */
void kbd_core_prepare_recovery(kbd_state_t *s);

/*
 * Poll the controller once.
 *
 * Retries a failed transfer up to KBD_CORE_READ_ATTEMPTS times, then resets
 * the bus if the recovery interval has elapsed. Returns a cooked key (ASCII,
 * control code, or 3/0x1D for Break) or -1 when no new key event fired.
 */
int kbd_core_poll(kbd_state_t *s, const kbd_io_t *io, uint32_t now_ms, bool terminal);

/* Return a synthetic repeat of the held key when one is due, else -1. */
int kbd_core_repeat(kbd_state_t *s, uint32_t now_ms);

/* Clear edge/repeat tracking so the next press fires immediately. */
void kbd_core_clear_repeat(kbd_state_t *s);

/* Throttled controller-reset gate shared by key and battery transfers. */
bool kbd_core_should_recover(kbd_state_t *s, uint32_t now_ms);

bool kbd_core_controller_ok(const kbd_state_t *s);
uint32_t kbd_core_transport_errors(const kbd_state_t *s);
uint32_t kbd_core_recoveries(const kbd_state_t *s);

/* Record the result of a transport probe outside the normal poll path. */
void kbd_core_note_transport(kbd_state_t *s, bool ok);

/* Decode the two-byte battery register. */
int kbd_core_battery_decode(uint16_t raw, bool *charging);

/*
 * Read the battery percentage (0-100) or -1. Retries a failed transfer, then
 * resets the bus at most once per recovery interval and retries once.
 */
int kbd_core_read_battery(kbd_state_t *s, const kbd_io_t *io, uint32_t now_ms, bool *charging);

/* Write one controller register with bounded retry after recovery. */
bool kbd_core_write_reg(kbd_state_t *s, const kbd_io_t *io, uint32_t now_ms, uint8_t reg,
                        uint8_t value);

/*
 * Apply backlight brightness. Only an LCD backlight write updates *applied,
 * so callers keep reporting the last brightness the panel accepted.
 */
bool kbd_core_set_backlight(kbd_state_t *s, const kbd_io_t *io, uint32_t now_ms, uint8_t level,
                            uint8_t *applied);

/* Bounded controller self-test for key and battery registers. */
bool kbd_core_selftest(kbd_state_t *s, const kbd_io_t *io, uint32_t now_ms, bool initialized,
                       kbd_diagnostic_t *out);
