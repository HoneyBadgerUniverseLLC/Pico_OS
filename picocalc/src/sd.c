/*
 * sd.c — Minimal SD card SPI block driver for Clockwork PicoCalc
 *
 * Supports SD v1, v2, and SDHC/SDXC cards.
 * Uses SPI0 with the pin assignments in picocalc_hw.h.
 *
 * Reference: SD Physical Layer Specification v6.00 Section 7 (SPI mode).
 */

#include "sd.h"
#include "core/sd_core.h"
#include "metrics.h"
#include "picocalc_hw.h"

#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/gpio.h"

/* Fed during long card operations so a slow-to-settle card cannot trip the
   firmware watchdog (provided by hardware/watchdog.h). */
extern void watchdog_update(void);

/* ------------------------------------------------------------------ */
/* SPI helpers                                                          */
/* ------------------------------------------------------------------ */

#define SD_BLOCK_SIZE 512

static int _use_bitbang = 1;
static sd_state_t _sd;
static bool _det_ready = false;

static inline void _cs_set(bool high) {
    gpio_put(SD_PIN_CS, high ? 1 : 0);
}

static void _bitbang_init(void) {
    gpio_init(SD_PIN_SCK);
    gpio_init(SD_PIN_MOSI);
    gpio_init(SD_PIN_MISO);
    gpio_init(SD_PIN_CS);

    gpio_set_function(SD_PIN_SCK, GPIO_FUNC_SIO);
    gpio_set_function(SD_PIN_MOSI, GPIO_FUNC_SIO);
    gpio_set_function(SD_PIN_MISO, GPIO_FUNC_SIO);
    gpio_set_function(SD_PIN_CS, GPIO_FUNC_SIO);

    gpio_set_dir(SD_PIN_SCK, GPIO_OUT);
    gpio_set_dir(SD_PIN_MOSI, GPIO_OUT);
    gpio_set_dir(SD_PIN_MISO, GPIO_IN);
    gpio_set_dir(SD_PIN_CS, GPIO_OUT);

    gpio_set_drive_strength(SD_PIN_SCK, GPIO_DRIVE_STRENGTH_8MA);
    gpio_set_drive_strength(SD_PIN_MOSI, GPIO_DRIVE_STRENGTH_8MA);
    gpio_pull_up(SD_PIN_MISO);
    gpio_set_input_hysteresis_enabled(SD_PIN_MISO, true);

    gpio_put(SD_PIN_SCK, 0);
    gpio_put(SD_PIN_MOSI, 1);
    gpio_put(SD_PIN_CS, 1);
}

static uint8_t _spi_xchg(uint8_t out) {
    if (_use_bitbang) {
        uint8_t in = 0;
        for (int i = 0; i < 8; i++) {
            gpio_put(SD_PIN_MOSI, (out & 0x80u) ? 1 : 0);
            busy_wait_us_32(2);
            gpio_put(SD_PIN_SCK, 1);
            in = (uint8_t)((in << 1) | (gpio_get(SD_PIN_MISO) ? 1 : 0));
            busy_wait_us_32(2);
            gpio_put(SD_PIN_SCK, 0);
            out <<= 1;
        }
        return in;
    }

    uint8_t in = 0xFF;
    spi_write_read_blocking(SD_SPI_PORT, &out, &in, 1);
    return in;
}

/* ------------------------------------------------------------------ */
/* Transport adapter                                                    */
/* ------------------------------------------------------------------ */

static uint8_t _io_xchg(void *ctx, uint8_t out) {
    (void)ctx;
    return _spi_xchg(out);
}

static void _io_set_cs(void *ctx, bool high) {
    (void)ctx;
    _cs_set(high);
}

static void _io_delay_us(void *ctx, uint32_t us) {
    (void)ctx;
    busy_wait_us_32(us);
}

static void _io_sleep_ms(void *ctx, uint32_t ms) {
    (void)ctx;
    sleep_ms(ms);
}

static void _io_watchdog(void *ctx) {
    (void)ctx;
    watchdog_update();
}

static uint32_t _io_time_us(void *ctx) {
    (void)ctx;
    return time_us_32();
}

static bool _io_card_present(void *ctx) {
    (void)ctx;
    return !gpio_get(SD_PIN_DET);
}

static void _io_begin(void *ctx) {
    (void)ctx;
    /* Use the more tolerant PicoCalc-style bit-banged transport. */
    _bitbang_init();
}

static const sd_io_t _sd_io = {
    .xchg = _io_xchg,
    .set_cs = _io_set_cs,
    .delay_us = _io_delay_us,
    .sleep_ms = _io_sleep_ms,
    .watchdog = _io_watchdog,
    .time_us = _io_time_us,
    .card_present = _io_card_present,
    .begin = _io_begin,
};

/* ------------------------------------------------------------------ */
/* Public API                                                           */
/* ------------------------------------------------------------------ */

const char *sd_init_stage(void) { return sd_core_stage(&_sd); }

static void _detect_pin_init(void) {
    if (_det_ready) return;
    gpio_init(SD_PIN_DET);
    gpio_set_dir(SD_PIN_DET, GPIO_IN);
    gpio_pull_up(SD_PIN_DET);
    _det_ready = true;
}

sd_result_t sd_init(void) {
    if (_sd.inited) return SD_OK;
    _detect_pin_init();
    return sd_core_init(&_sd, &_sd_io);
}

sd_result_t sd_read_block(uint32_t lba, uint8_t *buf) {
    sd_result_t r = sd_core_read_block(&_sd, lba, buf);
    if (r == SD_OK) metrics_sd_record(false, SD_BLOCK_SIZE);
    return r;
}

sd_result_t sd_write_block(uint32_t lba, const uint8_t *buf) {
#ifdef PICOOS_SD_READ_ONLY
    (void)lba;
    (void)buf;
    return SD_ERROR;
#endif
    sd_result_t r = sd_core_write_block(&_sd, lba, buf);
    if (r == SD_OK) metrics_sd_record(true, SD_BLOCK_SIZE);
    return r;
}

const char *sd_result_str(sd_result_t r) {
    switch (r) {
    case SD_OK:
        return "OK";
    case SD_ERROR:
        return "error";
    case SD_TIMEOUT:
        return "timeout";
    case SD_NOCARD:
        return "no card";
    default:
        return "unknown";
    }
}
