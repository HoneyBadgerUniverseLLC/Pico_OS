/*
 * kbd.c — I2C keyboard driver for Clockwork PicoCalc
 *
 * The STM32 co-processor is at I2C address 0x1F on i2c1 (GPIO 6/7).
 * Protocol derived from the Clockwork reference driver (i2ckbd).
 */

#include "kbd.h"
#include "picocalc_hw.h"
#include "core1.h"
#include "core/kbd_core.h"

#include "pico/stdlib.h"
#include "pico/mutex.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"

#include <stdio.h>
#include <string.h>

#define KBD_I2C_TIMEOUT_US 50000u
#define KBD_READY_MS 16u
#define KBD_MUTEX_TIMEOUT_MS 25u

static int _inited = 0;
static bool _last_charging = false;

/* Protect I2C1 access: core0 (shell/apps) and core1 (status bar) both
 * touch the keyboard controller on RP2350. */
static mutex_t _kbd_i2c_mtx;

/* Portable event, retry and repeat state shared with the host tests. */
static kbd_state_t _kbd;

static uint32_t _kbd_now_ms(void) {
    return (uint32_t)to_ms_since_boot(get_absolute_time());
}

/* Recover stuck I2C bus.  De-init the peripheral, bit-bang SCL until SDA
 * is released, issue a STOP, then re-init the controller. */
/* Open drain recovery: never drive either bus line high. */
static bool _kbd_wait_scl(void) {
    for (unsigned i = 0; i < 100; ++i) {
        if (gpio_get(KBD_PIN_SCL)) return true;
        busy_wait_us_32(10);
    }
    return false;
}

static bool _kbd_bus_recover(void) {
    _last_charging = false;
    i2c_deinit(KBD_I2C_PORT);
    gpio_set_dir(KBD_PIN_SDA, GPIO_IN);
    gpio_set_dir(KBD_PIN_SCL, GPIO_IN);
    gpio_put(KBD_PIN_SDA, 0);
    gpio_put(KBD_PIN_SCL, 0);
    gpio_set_function(KBD_PIN_SDA, GPIO_FUNC_SIO);
    gpio_set_function(KBD_PIN_SCL, GPIO_FUNC_SIO);
    gpio_pull_up(KBD_PIN_SDA);
    gpio_pull_up(KBD_PIN_SCL);
    if (_kbd_wait_scl()) {
        for (unsigned i = 0; i < 9 && !gpio_get(KBD_PIN_SDA); ++i) {
            gpio_set_dir(KBD_PIN_SCL, GPIO_OUT);
            busy_wait_us_32(10);
            gpio_set_dir(KBD_PIN_SCL, GPIO_IN);
            if (!_kbd_wait_scl()) break;
            busy_wait_us_32(10);
        }
        if (gpio_get(KBD_PIN_SCL) && gpio_get(KBD_PIN_SDA)) {
            gpio_set_dir(KBD_PIN_SCL, GPIO_OUT);
            gpio_set_dir(KBD_PIN_SDA, GPIO_OUT);
            busy_wait_us_32(10);
            gpio_set_dir(KBD_PIN_SCL, GPIO_IN);
            (void)_kbd_wait_scl();
            busy_wait_us_32(10);
            gpio_set_dir(KBD_PIN_SDA, GPIO_IN);
        }
    }
    gpio_set_dir(KBD_PIN_SDA, GPIO_IN);
    gpio_set_dir(KBD_PIN_SCL, GPIO_IN);
    i2c_init(KBD_I2C_PORT, KBD_I2C_SPEED);
    gpio_set_function(KBD_PIN_SDA, GPIO_FUNC_I2C);
    gpio_set_function(KBD_PIN_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(KBD_PIN_SDA);
    gpio_pull_up(KBD_PIN_SCL);

    /* A re-initialized peripheral is not proof the co-processor is back.
     * Run one full register exchange before reporting success. */
    uint8_t reg = KBD_REG_KEY;
    if (i2c_write_timeout_us(KBD_I2C_PORT, KBD_I2C_ADDR, &reg, 1, false, KBD_I2C_TIMEOUT_US) != 1)
        return false;
    sleep_ms(KBD_READY_MS);
    uint16_t drain = 0;
    return i2c_read_timeout_us(KBD_I2C_PORT, KBD_I2C_ADDR, (uint8_t *)&drain, 2, false,
                               KBD_I2C_TIMEOUT_US) == 2;
}

/* Throttle resets so a dead controller is probed at most once per interval. */
static bool _kbd_recover_throttled(void) {
    if (!kbd_core_should_recover(&_kbd, _kbd_now_ms())) return false;
    kbd_core_prepare_recovery(&_kbd);
    if (!_kbd_bus_recover()) return false;
    if (_kbd.recoveries != UINT32_MAX) _kbd.recoveries++;
    return true;
}

static bool _kbd_write_reg(uint8_t reg, uint8_t value) {
    if (!_inited) return false;
    uint8_t msg[2] = { reg, value };
    if (i2c_write_timeout_us(KBD_I2C_PORT, KBD_I2C_ADDR, msg, 2, false, KBD_I2C_TIMEOUT_US) == 2)
        return true;
    if (_kbd_recover_throttled() &&
        i2c_write_timeout_us(KBD_I2C_PORT, KBD_I2C_ADDR, msg, 2, false, KBD_I2C_TIMEOUT_US) == 2)
        return true;
    return false;
}

static int _kbd_read_reg16(uint8_t reg, uint16_t *out) {
    if (!_inited) return -1;
    if (i2c_write_timeout_us(KBD_I2C_PORT, KBD_I2C_ADDR, &reg, 1, false, KBD_I2C_TIMEOUT_US) != 1)
        return -1;
    sleep_ms(KBD_READY_MS);
    uint16_t value = 0;
    if (i2c_read_timeout_us(KBD_I2C_PORT, KBD_I2C_ADDR, (uint8_t *)&value, 2, false,
                            KBD_I2C_TIMEOUT_US) != 2)
        return -1;
    *out = value;
    return 0;
}

static int _kbd_battery_decode(uint16_t raw, bool *charging) {
    uint8_t pct = (uint8_t)(raw >> 8);
    if (charging) *charging = (pct & 0x80) != 0;
    pct &= 0x7F;
    return pct > 100 ? 100 : (int)pct;
}

void kbd_init(void) {
    mutex_init(&_kbd_i2c_mtx);
    kbd_core_reset(&_kbd);
    i2c_init(KBD_I2C_PORT, KBD_I2C_SPEED);
    gpio_set_function(KBD_PIN_SDA, GPIO_FUNC_I2C);
    gpio_set_function(KBD_PIN_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(KBD_PIN_SDA);
    gpio_pull_up(KBD_PIN_SCL);
    _inited = 1;
}

static int _kbd_transport_read(void *ctx, uint16_t *raw) {
    (void)ctx;
    if (!_inited) return -1;

    uint8_t reg = KBD_REG_KEY;
    int ret = i2c_write_timeout_us(KBD_I2C_PORT, KBD_I2C_ADDR, &reg, 1, false, KBD_I2C_TIMEOUT_US);
    if (ret != 1) return -1;

    /* The co-processor needs ~16 ms to prepare the response. */
    uint32_t sleep_start = time_us_32();
    sleep_ms(KBD_READY_MS);
    core1_metrics_add_idle(time_us_32() - sleep_start);

    uint16_t buf = 0;
    ret = i2c_read_timeout_us(KBD_I2C_PORT, KBD_I2C_ADDR, (uint8_t *)&buf, 2, false,
                              KBD_I2C_TIMEOUT_US);
    if (ret != 2) return -1;
    *raw = buf;
    return 0;
}

static bool _kbd_transport_recover(void *ctx) {
    (void)ctx;
    return _kbd_bus_recover();
}

static const kbd_io_t _kbd_io = {
    .read = _kbd_transport_read,
    .recover = _kbd_transport_recover,
    .ctx = NULL,
};

static int read_key(bool terminal) {
    if (!_inited) return -1;
    if (!mutex_enter_timeout_ms(&_kbd_i2c_mtx, KBD_MUTEX_TIMEOUT_MS)) return -1;
    int result = kbd_core_poll(&_kbd, &_kbd_io, _kbd_now_ms(), terminal);
    mutex_exit(&_kbd_i2c_mtx);
    return result;
}

int kbd_getc(void) { return read_key(false); }

int kbd_terminal_getc(void) { return read_key(true); }

int kbd_get_repeat(void) { return kbd_core_repeat(&_kbd, _kbd_now_ms()); }

void kbd_clear_repeat(void) { kbd_core_clear_repeat(&_kbd); }

/* Ignore the menu selection key until release or a different key. */
void kbd_suppress_held(void) { kbd_core_prepare_recovery(&_kbd); }

bool kbd_controller_ok(void) { return kbd_core_controller_ok(&_kbd); }

uint32_t kbd_controller_errors(void) { return kbd_core_transport_errors(&_kbd); }

static uint8_t applied_level;
uint8_t kbd_backlight(void) { return applied_level; }

void kbd_set_backlight(uint8_t level) {
    if (!_inited) return;

    /* PicoCalc exposes two distinct backlights over I2C:
       0x85 -> LCD panel backlight, 0x8A -> keyboard backlight. */
    uint8_t lcd_level = level;
    if (lcd_level > 240) lcd_level = 240;
    if (lcd_level > 0 && lcd_level < 16) lcd_level = 16;

    if (!mutex_enter_timeout_ms(&_kbd_i2c_mtx, KBD_MUTEX_TIMEOUT_MS)) return;
    bool lcd_ok = _kbd_write_reg(KBD_REG_LCD_BKLT, lcd_level);
    (void)_kbd_write_reg(KBD_REG_KBD_BKLT, level);
    /* Keep reporting the last brightness the panel actually accepted. */
    if (lcd_ok) applied_level = level;
    mutex_exit(&_kbd_i2c_mtx);
}

int kbd_battery_percent(void) {
    int result = -1;
    if (!_inited) return -1;

    if (!mutex_enter_timeout_ms(&_kbd_i2c_mtx, KBD_MUTEX_TIMEOUT_MS)) return -1;

    uint8_t reg = KBD_REG_BAT;
    int ret = i2c_write_timeout_us(KBD_I2C_PORT, KBD_I2C_ADDR, &reg, 1, false, KBD_I2C_TIMEOUT_US);
    if (ret != 1) {
        _last_charging = false;
        (void)_kbd_recover_throttled();
        goto kbd_bat_done;
    }

    sleep_ms(KBD_READY_MS);

    uint16_t buf = 0;
    ret = i2c_read_timeout_us(KBD_I2C_PORT, KBD_I2C_ADDR, (uint8_t *)&buf, 2, false,
                              KBD_I2C_TIMEOUT_US);
    if (ret != 2) {
        _last_charging = false;
        (void)_kbd_recover_throttled();
        goto kbd_bat_done;
    }

    _last_charging = false;
    result = _kbd_battery_decode(buf, &_last_charging);

kbd_bat_done:
    mutex_exit(&_kbd_i2c_mtx);
    return result;
}

bool kbd_selftest(kbd_diagnostic_t *out) {
    if (!out) return false;
    memset(out, 0, sizeof *out);
    out->key_raw = -1;
    out->battery_raw = -1;
    out->battery_percent = -1;
    out->initialized = _inited != 0;
    if (!_inited) return false;

    if (!mutex_enter_timeout_ms(&_kbd_i2c_mtx, 100)) return false;

    uint16_t raw = 0;
    bool key_ok = _kbd_read_reg16(KBD_REG_KEY, &raw) == 0;
    if (key_ok) out->key_raw = (int)raw;

    bool bat_ok = _kbd_read_reg16(KBD_REG_BAT, &raw) == 0;
    if (bat_ok) {
        out->battery_raw = (int)raw;
        out->battery_percent = _kbd_battery_decode(raw, &out->charging);
    }

    if ((!key_ok || !bat_ok) && _kbd_recover_throttled()) {
        if (!key_ok && _kbd_read_reg16(KBD_REG_KEY, &raw) == 0) {
            out->key_raw = (int)raw;
            key_ok = true;
        }
        if (!bat_ok && _kbd_read_reg16(KBD_REG_BAT, &raw) == 0) {
            out->battery_raw = (int)raw;
            out->battery_percent = _kbd_battery_decode(raw, &out->charging);
            bat_ok = true;
        }
    }

    bool ok = key_ok && bat_ok;
    kbd_core_note_transport(&_kbd, ok);
    _last_charging = bat_ok ? out->charging : false;
    out->controller_ok = kbd_core_controller_ok(&_kbd);
    out->failed_polls = kbd_core_transport_errors(&_kbd);
    out->recoveries = kbd_core_recoveries(&_kbd);
    mutex_exit(&_kbd_i2c_mtx);
    return ok;
}

bool kbd_is_charging(void) {
    return _last_charging;
}
