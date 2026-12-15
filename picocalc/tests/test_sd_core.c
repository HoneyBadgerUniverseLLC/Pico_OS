/*
 * test_sd_core.c — scripted SPI SD card for the real protocol engine.
 *
 * The fake card decodes command packets and answers at byte level, including
 * data tokens, CRC16, write data phases and busy (MISO low) intervals. It can
 * withhold CMD55, delay readiness, reject commands and remove the card so
 * initialization and block-I/O bounds are exercised without hardware.
 */

#include "core/sd_core.h"
#include "test_util.h"

#include <string.h>

#define FAKE_SECTORS 8

typedef struct {
    /* Card configuration. */
    bool present;
    bool detect_present;
    bool legacy;
    bool sdhc;
    int acmd41_idle;
    int acmd41_left;
    bool cmd55_no_reply_always;
    int cmd55_miss_budget;
    bool cmd55_reject_always;
    bool remove_after_cmd8;
    bool busy_after_cmd8;
    uint32_t busy_after_cmd8_polls;
    int read_bad_crc;
    bool read_no_token;
    int write_busy_polls;
    uint32_t busy_polls;

    /* Instrumentation. */
    uint32_t now_us;
    int xchg_calls;
    int watchdog_calls;
    int cmd0_calls;
    int cmd8_calls;
    int cmd55_calls;
    int acmd41_calls;
    int cmd1_calls;
    int cmd58_calls;
    int cmd16_calls;
    int cmd17_calls;
    int cmd24_calls;
    int write_blocks;
    int crc_errors;
    uint8_t last_cmd55_r1;
    uint8_t last_cmd_r1;

    /* Card state. */
    uint8_t disk[FAKE_SECTORS * 512];
    uint8_t cmd_buf[6];
    int cmd_len;
    uint8_t resp[600];
    int resp_len;
    int resp_pos;
    int resp_delay;
    bool remove_on_resp_end;
    bool busy_on_resp_end;
    uint32_t busy_on_resp_end_polls;
    int write_stage;
    uint32_t write_lba;
    uint8_t write_buf[514];
    int write_len;
    uint32_t busy_after_write;
    bool cs_high;
} fake_card_t;

static void fake_reset(fake_card_t *c) {
    memset(c, 0, sizeof *c);
    c->present = true;
    c->detect_present = true;
    c->sdhc = true;
    c->acmd41_idle = 1;
    c->acmd41_left = 1;
    c->write_busy_polls = 2;
    c->cs_high = true;
    for (int i = 0; i < FAKE_SECTORS * 512; i++) {
        c->disk[i] = (uint8_t)((i * 37u + 11u) & 0xFFu);
    }
}

static uint16_t fake_crc16(const uint8_t *data, size_t len) {
    uint16_t crc = 0;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int j = 0; j < 8; j++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static void fake_respond(fake_card_t *c, const uint8_t *bytes, int len) {
    if (len > (int)sizeof c->resp) len = (int)sizeof c->resp;
    if (len > 0) memcpy(c->resp, bytes, (size_t)len);
    c->resp_len = len;
    c->resp_pos = 0;
    c->resp_delay = 0;
}

static void fake_respond1(fake_card_t *c, uint8_t r1) {
    fake_respond(c, &r1, 1);
}

static void fake_handle_cmd(fake_card_t *c) {
    uint8_t index = (uint8_t)(c->cmd_buf[0] & 0x3Fu);
    uint32_t arg = ((uint32_t)c->cmd_buf[1] << 24) | ((uint32_t)c->cmd_buf[2] << 16) |
                   ((uint32_t)c->cmd_buf[3] << 8) | (uint32_t)c->cmd_buf[4];

    switch (index) {
    case 0:
        c->cmd0_calls++;
        c->acmd41_left = c->acmd41_idle;
        fake_respond1(c, 0x01);
        break;
    case 8: {
        c->cmd8_calls++;
        if (c->legacy) {
            fake_respond1(c, 0x05);
        } else {
            uint8_t r7[5] = {0x01, 0x00, 0x00, 0x01, 0xAA};
            fake_respond(c, r7, 5);
        }
        if (c->remove_after_cmd8) c->remove_on_resp_end = true;
        if (c->busy_after_cmd8) {
            c->busy_on_resp_end = true;
            c->busy_on_resp_end_polls = c->busy_after_cmd8_polls;
        }
        break;
    }
    case 55:
        c->cmd55_calls++;
        if (c->legacy) {
            c->last_cmd55_r1 = 0x05;
            fake_respond1(c, 0x05);
        } else if (c->cmd55_no_reply_always) {
            c->last_cmd55_r1 = 0xFF;
            fake_respond(c, NULL, 0);
        } else if (c->cmd55_miss_budget > 0) {
            c->cmd55_miss_budget--;
            c->last_cmd55_r1 = 0xFF;
            fake_respond(c, NULL, 0);
        } else if (c->cmd55_reject_always) {
            c->last_cmd55_r1 = 0x05;
            fake_respond1(c, 0x05);
        } else {
            c->last_cmd55_r1 = 0x00;
            fake_respond1(c, 0x00);
        }
        break;
    case 41:
        c->acmd41_calls++;
        if (c->acmd41_left > 0) {
            c->acmd41_left--;
            c->last_cmd_r1 = 0x01;
            fake_respond1(c, 0x01);
        } else {
            c->last_cmd_r1 = 0x00;
            fake_respond1(c, 0x00);
        }
        break;
    case 1:
        c->cmd1_calls++;
        if (c->acmd41_left > 0) {
            c->acmd41_left--;
            fake_respond1(c, 0x01);
        } else {
            fake_respond1(c, 0x00);
        }
        break;
    case 58: {
        c->cmd58_calls++;
        uint8_t ocr[5] = {0x00, (uint8_t)(c->sdhc ? 0xC0 : 0x80), 0xFF, 0x80, 0x00};
        fake_respond(c, ocr, 5);
        break;
    }
    case 16:
        c->cmd16_calls++;
        fake_respond1(c, 0x00);
        break;
    case 17: {
        c->cmd17_calls++;
        if (c->read_no_token) {
            fake_respond1(c, 0x00);
            break;
        }
        uint32_t lba = c->sdhc ? arg : arg / 512u;
        if (lba >= FAKE_SECTORS) {
            fake_respond1(c, 0x00);
            break;
        }
        uint8_t buf[1 + 1 + 512 + 2];
        buf[0] = 0x00;
        buf[1] = 0xFE;
        memcpy(buf + 2, c->disk + lba * 512u, 512);
        uint16_t crc = fake_crc16(buf + 2, 512);
        if (c->read_bad_crc > 0) {
            c->read_bad_crc--;
            crc ^= 0xFFFFu;
            c->crc_errors++;
        }
        buf[514] = (uint8_t)(crc >> 8);
        buf[515] = (uint8_t)crc;
        fake_respond(c, buf, (int)sizeof buf);
        break;
    }
    case 24:
        c->cmd24_calls++;
        c->write_lba = c->sdhc ? arg : arg / 512u;
        c->write_stage = 1;
        c->write_len = 0;
        fake_respond1(c, 0x00);
        break;
    default:
        fake_respond1(c, 0x05);
        break;
    }
}

static void fake_cs(void *ctx, bool high) {
    fake_card_t *c = ctx;
    c->cs_high = high;
    if (high) {
        c->cmd_len = 0;
        c->resp_len = 0;
        c->resp_pos = 0;
        c->write_stage = 0;
        c->remove_on_resp_end = false;
    }
}

static uint8_t fake_xchg(void *ctx, uint8_t out) {
    fake_card_t *c = ctx;
    c->xchg_calls++;
    c->now_us += 40u;

    if (!c->present) return 0xFF;
    if (c->busy_polls > 0) {
        c->busy_polls--;
        return 0x00;
    }
    if (c->busy_after_write > 0) {
        c->busy_after_write--;
        return 0x00;
    }

    if (c->resp_pos < c->resp_len) {
        if (c->resp_delay > 0) {
            c->resp_delay--;
            return 0xFF;
        }
        uint8_t b = c->resp[c->resp_pos++];
        if (c->resp_pos == c->resp_len) {
            c->resp_pos = 0;
            c->resp_len = 0;
            if (c->remove_on_resp_end) {
                c->present = false;
                c->detect_present = false;
                c->remove_on_resp_end = false;
            }
            if (c->busy_on_resp_end) {
                c->busy_polls = c->busy_on_resp_end_polls;
                c->busy_on_resp_end = false;
            }
        }
        return b;
    }

    if (c->write_stage == 1) {
        if (out == 0xFE) {
            c->write_stage = 2;
            c->write_len = 0;
        }
        return 0xFF;
    }
    if (c->write_stage == 2) {
        if (c->write_len < (int)sizeof c->write_buf) c->write_buf[c->write_len] = out;
        c->write_len++;
        if (c->write_len == 512 + 2) c->write_stage = 3;
        return 0xFF;
    }
    if (c->write_stage == 3) {
        c->write_stage = 4;
        c->busy_after_write = (uint32_t)c->write_busy_polls;
        return 0x05;
    }
    if (c->write_stage == 4) {
        if (c->write_lba < FAKE_SECTORS) {
            memcpy(c->disk + c->write_lba * 512u, c->write_buf, 512);
            c->write_blocks++;
        }
        c->write_stage = 0;
        return 0xFF;
    }

    if (out == 0xFF) return 0xFF;
    if (c->cmd_len == 0) {
        if ((out & 0xC0u) == 0x40u) {
            c->cmd_buf[0] = out;
            c->cmd_len = 1;
        }
        return 0xFF;
    }
    if (c->cmd_len < 6) {
        c->cmd_buf[c->cmd_len++] = out;
        if (c->cmd_len == 6) {
            fake_handle_cmd(c);
            c->cmd_len = 0;
        }
    }
    return 0xFF;
}

static void fake_sleep_ms(void *ctx, uint32_t ms) {
    fake_card_t *c = ctx;
    c->now_us += ms * 1000u;
}

static void fake_delay_us(void *ctx, uint32_t us) {
    fake_card_t *c = ctx;
    c->now_us += us;
}

static void fake_watchdog(void *ctx) {
    fake_card_t *c = ctx;
    c->watchdog_calls++;
}

static uint32_t fake_time_us(void *ctx) {
    fake_card_t *c = ctx;
    return c->now_us;
}

static bool fake_card_present(void *ctx) {
    fake_card_t *c = ctx;
    return c->detect_present;
}

static void fake_begin(void *ctx) {
    (void)ctx;
}

static const sd_io_t fake_io_template = {
    .xchg = fake_xchg,
    .set_cs = fake_cs,
    .delay_us = fake_delay_us,
    .sleep_ms = fake_sleep_ms,
    .watchdog = fake_watchdog,
    .time_us = fake_time_us,
    .card_present = fake_card_present,
    .begin = fake_begin,
};

static sd_io_t fake_io_for(fake_card_t *c) {
    sd_io_t io = fake_io_template;
    io.ctx = c;
    return io;
}

static void test_absent_card(void) {
    fake_card_t card;
    fake_reset(&card);
    card.present = false;
    card.detect_present = false;
    sd_state_t state;
    sd_core_reset(&state);

    sd_io_t io = fake_io_for(&card);
    sd_result_t r = sd_core_init(&state, &io);
    CHECK_EQ(r, SD_NOCARD);
    CHECK_STR_EQ(sd_core_stage(&state), "CMD0");
    CHECK(card.now_us < 200000u);
    CHECK_EQ(card.cmd24_calls, 0);
    CHECK_EQ(card.write_blocks, 0);

    uint8_t block[512];
    memset(block, 0x5A, sizeof block);
    r = sd_core_write_block(&state, 0, block);
    CHECK_EQ(r, SD_NOCARD);
    CHECK_EQ(card.cmd24_calls, 0);
    CHECK_EQ(card.write_blocks, 0);

    r = sd_core_read_block(&state, 0, block);
    CHECK_EQ(r, SD_NOCARD);
    CHECK_EQ(card.cmd17_calls, 0);
}

static void test_v2_init_read_write(void) {
    fake_card_t card;
    fake_reset(&card);
    sd_state_t state;
    sd_io_t io = fake_io_for(&card);
    sd_core_reset(&state);

    CHECK_EQ(sd_core_init(&state, &io), SD_OK);
    CHECK_STR_EQ(sd_core_stage(&state), "ready");
    CHECK(state.inited);
    CHECK(state.sdhc);
    CHECK_EQ(card.cmd0_calls, 1);
    CHECK_EQ(card.cmd8_calls, 1);
    CHECK_EQ(card.cmd55_calls, 2);
    CHECK_EQ(card.acmd41_calls, 2);
    CHECK_EQ(card.cmd58_calls, 1);
    CHECK_EQ(card.cmd16_calls, 0);
    CHECK_EQ(card.cmd17_calls, 0);
    CHECK_EQ(card.cmd24_calls, 0);
    CHECK(state.watchdog_feeds > 0);
    CHECK(card.watchdog_calls > 0);

    /* A second sd_init reuses the initialized card. */
    int cmd0_before = card.cmd0_calls;
    CHECK_EQ(sd_core_init(&state, &io), SD_OK);
    CHECK_EQ(card.cmd0_calls, cmd0_before);

    uint8_t read[512];
    CHECK_EQ(sd_core_read_block(&state, 3, read), SD_OK);
    CHECK_EQ(card.cmd17_calls, 1);
    CHECK_EQ(memcmp(read, card.disk + 3 * 512, 512), 0);

    uint8_t write[512];
    for (int i = 0; i < 512; i++)
        write[i] = (uint8_t)(i ^ 0xA5);
    CHECK_EQ(sd_core_write_block(&state, 5, write), SD_OK);
    CHECK_EQ(card.cmd24_calls, 1);
    CHECK_EQ(card.write_blocks, 1);
    CHECK_EQ(memcmp(card.disk + 5 * 512, write, 512), 0);

    memset(read, 0, sizeof read);
    CHECK_EQ(sd_core_read_block(&state, 5, read), SD_OK);
    CHECK_EQ(memcmp(read, write, 512), 0);
}

static void test_legacy_init_read(void) {
    fake_card_t card;
    fake_reset(&card);
    card.legacy = true;
    card.sdhc = false;
    card.acmd41_idle = 2;
    sd_state_t state;
    sd_io_t io = fake_io_for(&card);
    sd_core_reset(&state);

    CHECK_EQ(sd_core_init(&state, &io), SD_OK);
    CHECK_EQ(card.cmd8_calls, 1);
    CHECK(card.cmd55_calls >= 1);
    CHECK_EQ(card.cmd1_calls, 3);
    CHECK_EQ(card.acmd41_calls, 0);
    CHECK_EQ(card.cmd16_calls, 1);
    CHECK_EQ(card.cmd58_calls, 0);

    uint8_t read[512];
    CHECK_EQ(sd_core_read_block(&state, 2, read), SD_OK);
    CHECK_EQ(memcmp(read, card.disk + 2 * 512, 512), 0);
}

static void test_crc_retry(void) {
    fake_card_t card;
    fake_reset(&card);
    card.read_bad_crc = 1;
    sd_state_t state;
    sd_io_t io = fake_io_for(&card);
    sd_core_reset(&state);

    CHECK_EQ(sd_core_init(&state, &io), SD_OK);
    uint8_t read[512];
    CHECK_EQ(sd_core_read_block(&state, 1, read), SD_OK);
    CHECK_EQ(card.cmd17_calls, 2);
    CHECK_EQ(card.crc_errors, 1);
    CHECK_EQ(memcmp(read, card.disk + 512, 512), 0);
}

/*
 * First 3.2.1 boot evidence: every CMD55 attempt went unanswered and each
 * boot attempt spun until the two-second deadline. The bounded repair retries
 * twice, then performs at most two full CMD0/CMD8 reinitializations per
 * attempt while keeping the same response classification.
 */
static void test_cmd55_no_reply_boot_attempts(void) {
    fake_card_t card;
    fake_reset(&card);
    card.cmd55_no_reply_always = true;
    sd_state_t state;
    sd_core_reset(&state);
    sd_io_t io = fake_io_for(&card);

    for (int attempt = 1; attempt <= 3; attempt++) {
        uint32_t start_us = card.now_us;
        int cmd55_before = card.cmd55_calls;
        int cmd0_before = card.cmd0_calls;
        int write_before = card.write_blocks;
        int watchdog_before = card.watchdog_calls;

        sd_result_t r = sd_core_init(&state, &io);
        uint32_t elapsed_us = card.now_us - start_us;

        CHECK_EQ(r, SD_TIMEOUT);
        CHECK_STR_EQ(sd_core_stage(&state), "CMD55 no reply");
        CHECK_EQ(card.last_cmd55_r1, 0xFF);
        CHECK_EQ(card.cmd0_calls, cmd0_before + 3);
        CHECK_EQ(card.cmd55_calls - cmd55_before, 9);
        CHECK_EQ(state.reinit_count, 2);
        CHECK(card.watchdog_calls > watchdog_before);
        CHECK(elapsed_us >= 50000u);
        CHECK(elapsed_us < 300000u);
        CHECK_EQ(card.write_blocks, write_before);
    }
}

static void test_cmd55_transient_recovery(void) {
    fake_card_t card;
    fake_reset(&card);
    card.cmd55_miss_budget = 1;
    sd_state_t state;
    sd_core_reset(&state);
    sd_io_t io = fake_io_for(&card);

    CHECK_EQ(sd_core_init(&state, &io), SD_OK);
    CHECK_STR_EQ(sd_core_stage(&state), "ready");
    CHECK_EQ(card.cmd0_calls, 1);
    CHECK_EQ(card.cmd55_calls, 3);
    CHECK_EQ(state.reinit_count, 0);

    /* Three consecutive misses trigger one full card reset and recover. */
    fake_reset(&card);
    card.cmd55_miss_budget = 3;
    sd_core_reset(&state);
    io = fake_io_for(&card);
    uint32_t start_us = card.now_us;
    CHECK_EQ(sd_core_init(&state, &io), SD_OK);
    CHECK_STR_EQ(sd_core_stage(&state), "ready");
    CHECK_EQ(card.cmd0_calls, 2);
    CHECK_EQ(card.cmd55_calls, 5);
    CHECK_EQ(state.reinit_count, 1);
    CHECK(card.now_us - start_us < 300000u);
}

static void test_cmd55_rejected_boot(void) {
    fake_card_t card;
    fake_reset(&card);
    card.cmd55_reject_always = true;
    sd_state_t state;
    sd_io_t io = fake_io_for(&card);
    sd_core_reset(&state);

    uint32_t start_us = card.now_us;
    CHECK_EQ(sd_core_init(&state, &io), SD_TIMEOUT);
    CHECK_STR_EQ(sd_core_stage(&state), "CMD55 rejected");
    CHECK_EQ(card.last_cmd55_r1, 0x05);
    CHECK(card.now_us - start_us < 300000u);
    CHECK_EQ(card.cmd0_calls, 3);
    CHECK_EQ(card.cmd55_calls, 9);
    CHECK_EQ(state.reinit_count, 2);

    fake_reset(&card);
    card.cmd55_reject_always = true;
    sd_core_reset(&state);
    io = fake_io_for(&card);
    CHECK_EQ(sd_core_init(&state, &io), SD_TIMEOUT);
    CHECK_EQ(card.cmd0_calls, 3);
}

static void test_delayed_readiness(void) {
    fake_card_t card;
    fake_reset(&card);
    card.busy_polls = 120;
    sd_state_t state;
    sd_io_t io = fake_io_for(&card);
    sd_core_reset(&state);

    CHECK_EQ(sd_core_init(&state, &io), SD_OK);
    CHECK(card.xchg_calls > 120);
    CHECK_STR_EQ(sd_core_stage(&state), "ready");

    /* Busy after CMD8 is waited out before APP_CMD rather than misread. */
    fake_reset(&card);
    card.busy_after_cmd8 = true;
    card.busy_after_cmd8_polls = 200;
    sd_core_reset(&state);
    io = fake_io_for(&card);
    CHECK_EQ(sd_core_init(&state, &io), SD_OK);
    CHECK_STR_EQ(sd_core_stage(&state), "ready");
    CHECK_EQ(card.cmd0_calls, 1);
    CHECK_EQ(card.cmd55_calls, 2);
    CHECK_EQ(state.reinit_count, 0);

    /* Persistent busy at selection is bounded and feeds the watchdog. */
    fake_reset(&card);
    card.busy_polls = 0xFFFFFFFFu;
    sd_core_reset(&state);
    io = fake_io_for(&card);
    int xchg_before = card.xchg_calls;
    int watchdog_before = card.watchdog_calls;
    CHECK_EQ(sd_core_init(&state, &io), SD_TIMEOUT);
    CHECK_STR_EQ(sd_core_stage(&state), "CMD0 busy");
    CHECK(card.xchg_calls - xchg_before <= 11000);
    CHECK(card.watchdog_calls > watchdog_before);
}

static void test_removal_mid_init(void) {
    fake_card_t card;
    fake_reset(&card);
    card.remove_after_cmd8 = true;
    sd_state_t state;
    sd_core_reset(&state);
    sd_io_t io = fake_io_for(&card);

    uint32_t start_us = card.now_us;
    sd_result_t r = sd_core_init(&state, &io);
    CHECK_EQ(r, SD_NOCARD);
    CHECK_STR_EQ(sd_core_stage(&state), "card removed");
    CHECK(!card.present);
    CHECK_EQ(card.cmd55_calls, 0);
    CHECK(card.now_us - start_us < 200000u);
}

static void test_removal_after_init(void) {
    fake_card_t card;
    fake_reset(&card);
    sd_state_t state;
    sd_io_t io = fake_io_for(&card);
    sd_core_reset(&state);

    CHECK_EQ(sd_core_init(&state, &io), SD_OK);
    card.present = false;
    card.detect_present = false;

    uint8_t block[512];
    memset(block, 0x33, sizeof block);
    CHECK_EQ(sd_core_write_block(&state, 0, block), SD_NOCARD);
    CHECK_STR_EQ(sd_core_stage(&state), "card removed");
    CHECK_EQ(card.cmd24_calls, 0);
    CHECK_EQ(card.write_blocks, 0);

    CHECK_EQ(sd_core_read_block(&state, 0, block), SD_NOCARD);
    CHECK_EQ(card.cmd17_calls, 0);
    CHECK(!state.inited);
}

static void test_read_timeout_bounded_watchdog(void) {
    fake_card_t card;
    fake_reset(&card);
    card.read_no_token = true;
    sd_state_t state;
    sd_core_reset(&state);
    sd_io_t io = fake_io_for(&card);

    CHECK_EQ(sd_core_init(&state, &io), SD_OK);
    int watchdog_before = card.watchdog_calls;
    uint8_t block[512];
    CHECK_EQ(sd_core_read_block(&state, 0, block), SD_TIMEOUT);
    CHECK_EQ(card.cmd17_calls, 3);
    CHECK(card.watchdog_calls > watchdog_before);
    CHECK(!state.inited);
    CHECK_STR_EQ(sd_core_stage(&state), "read timeout");
}

void test_sd_core(void) {
    test_absent_card();
    test_v2_init_read_write();
    test_legacy_init_read();
    test_crc_retry();
    test_cmd55_no_reply_boot_attempts();
    test_cmd55_transient_recovery();
    test_cmd55_rejected_boot();
    test_delayed_readiness();
    test_removal_mid_init();
    test_removal_after_init();
    test_read_timeout_bounded_watchdog();
}
