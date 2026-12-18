#pragma once
/*
 * core/sd_core.h — portable SPI SD-card protocol engine.
 *
 * sd.c owns the PicoCalc pins, SPI/bit-bang transport and timing. This module
 * owns the SD command state machine, bounded initialization retries, block
 * reads/writes and diagnostics so the real driver logic can be driven with
 * scripted transport responses in host tests.
 */

#include <stdbool.h>
#include <stdint.h>

#include "sd.h"

typedef struct {
    uint8_t (*xchg)(void *ctx, uint8_t out);
    void (*set_cs)(void *ctx, bool high);
    void (*delay_us)(void *ctx, uint32_t us);
    void (*sleep_ms)(void *ctx, uint32_t ms);
    void (*watchdog)(void *ctx);
    uint32_t (*time_us)(void *ctx);
    /* Optional. Returns true when a card appears present. */
    bool (*card_present)(void *ctx);
    /* Optional one-time transport setup before the first command. */
    void (*begin)(void *ctx);
    void *ctx;
} sd_io_t;

typedef struct {
    const sd_io_t *io;
    bool inited;
    bool sdhc;
    bool inserted_hint;
    const char *stage;
    uint32_t init_attempts;
    uint32_t cmd55_no_reply;
    uint32_t cmd55_rejected;
    uint32_t reinit_count;
    uint32_t watchdog_feeds;
} sd_state_t;

/* Reset protocol state and diagnostics. */
void sd_core_reset(sd_state_t *s);

/* Current initialization stage, never NULL. */
const char *sd_core_stage(const sd_state_t *s);

/*
 * Initialize the card. Reuses an already-initialized card. Initialization
 * polls are bounded and service the watchdog through io->watchdog.
 */
sd_result_t sd_core_init(sd_state_t *s, const sd_io_t *io);

/* Read/write one 512-byte block. Re-initializes a dropped card as needed. */
sd_result_t sd_core_read_block(sd_state_t *s, uint32_t lba, uint8_t *buf);
sd_result_t sd_core_write_block(sd_state_t *s, uint32_t lba, const uint8_t *buf);
