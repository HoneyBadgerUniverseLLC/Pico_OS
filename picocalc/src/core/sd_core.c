/*
 * core/sd_core.c — portable SPI SD-card protocol engine.
 */

#include "core/sd_core.h"

#include <string.h>

/* Command tokens */
#define CMD0 (0x40 | 0)    /* GO_IDLE_STATE */
#define CMD1 (0x40 | 1)    /* SEND_OP_COND (MMC) */
#define CMD8 (0x40 | 8)    /* SEND_IF_COND */
#define CMD9 (0x40 | 9)    /* SEND_CSD */
#define CMD16 (0x40 | 16)  /* SET_BLOCKLEN */
#define CMD17 (0x40 | 17)  /* READ_SINGLE */
#define CMD24 (0x40 | 24)  /* WRITE_SINGLE */
#define CMD55 (0x40 | 55)  /* APP_CMD */
#define CMD58 (0x40 | 58)  /* READ_OCR */
#define ACMD41 (0x40 | 41) /* APP_SEND_OP_COND */

/* R1 response bits */
#define R1_IDLE 0x01
#define R1_ILLEGAL_CMD 0x04

/* Data tokens */
#define DATA_START_TOKEN 0xFE
#define DATA_ACCEPT_TOKEN 0x05

/* Timeouts and bounded recovery limits */
#define SD_READY_POLLS 10000
#define SD_READ_TIMEOUT 100000
#define SD_WRITE_TIMEOUT 100000
#define SD_INIT_TIMEOUT_US 2000000u
#define SD_CMD55_RETRY_LIMIT 3u
#define SD_INIT_REINIT_LIMIT 2u
#define SD_CMD55_RETRY_DELAY_MS 20u

#define SD_WATCHDOG_POLLS 1024u

typedef struct {
    bool sent;
    uint8_t r1;
} sd_cmd_result_t;

static uint8_t _xchg(const sd_state_t *s, uint8_t out) {
    return s->io->xchg(s->io->ctx, out);
}

static void _set_cs(const sd_state_t *s, bool high) {
    s->io->set_cs(s->io->ctx, high);
}

static void _delay_us(const sd_state_t *s, uint32_t us) {
    if (s->io->delay_us) s->io->delay_us(s->io->ctx, us);
}

static void _sleep_ms(const sd_state_t *s, uint32_t ms) {
    if (s->io->sleep_ms) s->io->sleep_ms(s->io->ctx, ms);
}

static void _watchdog(sd_state_t *s) {
    s->watchdog_feeds++;
    if (s->io->watchdog) s->io->watchdog(s->io->ctx);
}

static uint32_t _time_us(const sd_state_t *s) {
    return s->io->time_us ? s->io->time_us(s->io->ctx) : 0;
}

static bool _card_absent(const sd_state_t *s) {
    return s->io->card_present && !s->io->card_present(s->io->ctx);
}

static bool _card_removed_during_init(const sd_state_t *s) {
    return s->inserted_hint && _card_absent(s);
}

static uint32_t _elapsed_us(const sd_state_t *s, uint32_t start_us) {
    return (uint32_t)(_time_us(s) - start_us);
}

static void _flush(const sd_state_t *s, int n) {
    for (int i = 0; i < n; i++)
        _xchg(s, 0xFF);
}

static void _spi_read(const sd_state_t *s, uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++)
        buf[i] = _xchg(s, 0xFF);
}

static void _deselect(const sd_state_t *s) {
    _set_cs(s, true);
    _delay_us(s, 5);
    _xchg(s, 0xFF);
}

static int _wait_ready(sd_state_t *s, int max_retries) {
    for (int i = 0; i < max_retries; i++) {
        if (i > 0 && (unsigned)i % SD_WATCHDOG_POLLS == 0) _watchdog(s);
        if (_xchg(s, 0xFF) == 0xFF) return 1;
        _delay_us(s, 5);
    }
    return 0;
}

static int _select(sd_state_t *s) {
    _set_cs(s, false);
    _delay_us(s, 5);
    _xchg(s, 0xFF);
    if (_wait_ready(s, SD_READY_POLLS)) return 1;
    _deselect(s);
    return 0;
}

static uint8_t _crc7(const uint8_t *message, unsigned length) {
    const uint8_t poly = 0x89;
    uint8_t crc = 0;
    for (unsigned i = 0; i < length; i++) {
        crc ^= message[i];
        for (int j = 0; j < 8; j++) {
            crc = (crc & 0x80u) ? (uint8_t)((crc << 1) ^ (poly << 1)) : (uint8_t)(crc << 1);
        }
    }
    return (uint8_t)(crc >> 1);
}

static sd_cmd_result_t _cmd(sd_state_t *s, uint8_t cmd, uint32_t arg) {
    if (!_wait_ready(s, SD_READY_POLLS)) return (sd_cmd_result_t){false, 0xFF};

    uint8_t packet[5] = {cmd, (uint8_t)(arg >> 24), (uint8_t)(arg >> 16), (uint8_t)(arg >> 8),
                         (uint8_t)(arg)};

    for (int i = 0; i < 5; i++)
        _xchg(s, packet[i]);
    _xchg(s, (uint8_t)((_crc7(packet, 5) << 1) | 1));

    uint8_t r1 = 0xFF;
    for (int i = 0; i < 8; i++) {
        r1 = _xchg(s, 0xFF);
        if (!(r1 & 0x80)) break;
    }
    return (sd_cmd_result_t){true, r1};
}

static uint16_t _crc16(const uint8_t *data, size_t len) {
    uint16_t crc = 0;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int j = 0; j < 8; j++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

void sd_core_reset(sd_state_t *s) {
    if (!s) return;
    memset(s, 0, sizeof *s);
    s->stage = "start";
}

const char *sd_core_stage(const sd_state_t *s) {
    return s && s->stage ? s->stage : "start";
}

static sd_result_t _identify_card(sd_state_t *s, bool inserted, bool *is_v2_out) {
    if (_card_removed_during_init(s)) {
        s->stage = "card removed";
        return SD_NOCARD;
    }

    s->stage = "CMD0";
    if (!_select(s)) {
        s->stage = "CMD0 busy";
        return inserted ? SD_TIMEOUT : SD_NOCARD;
    }
    sd_cmd_result_t res = _cmd(s, CMD0, 0);
    _deselect(s);
    if (!res.sent) {
        s->stage = "CMD0 busy";
        return inserted ? SD_TIMEOUT : SD_NOCARD;
    }
    if (res.r1 != R1_IDLE) {
        if (res.r1 == 0xFF) return inserted ? SD_TIMEOUT : SD_NOCARD;
        return inserted ? SD_ERROR : SD_NOCARD;
    }

    if (_card_removed_during_init(s)) {
        s->stage = "card removed";
        return SD_NOCARD;
    }

    s->stage = "CMD8";
    if (!_select(s)) {
        s->stage = "CMD8 busy";
        return SD_TIMEOUT;
    }
    res = _cmd(s, CMD8, 0x000001AA);
    if (!res.sent) {
        _deselect(s);
        s->stage = "CMD8 busy";
        return SD_TIMEOUT;
    }
    bool is_v2 = res.r1 == R1_IDLE;
    if (is_v2) {
        uint8_t r7[4];
        _spi_read(s, r7, 4);
        _deselect(s);
        if (r7[2] != 1 || r7[3] != 0xAA) return SD_ERROR;
    } else {
        _deselect(s);
        if (res.r1 == 0xFF) return SD_TIMEOUT;
        if (res.r1 != (R1_IDLE | R1_ILLEGAL_CMD)) return SD_ERROR;
    }
    *is_v2_out = is_v2;
    return SD_OK;
}

static sd_result_t _wait_app_ready(sd_state_t *s, bool is_v2, uint32_t start_us, unsigned *reinits,
                                   bool *need_reinit) {
    bool legacy = false;
    unsigned cmd55_failures = 0;
    *need_reinit = false;

    for (;;) {
        _watchdog(s);
        if (_card_removed_during_init(s)) {
            s->stage = "card removed";
            return SD_NOCARD;
        }

        if (!legacy) {
            s->stage = "CMD55";
            sd_cmd_result_t res = {false, 0xFF};
            if (_select(s)) {
                res = _cmd(s, CMD55, 0);
                _deselect(s);
            }
            if (!res.sent) {
                s->stage = "CMD55 busy";
                cmd55_failures++;
            } else if (!is_v2 && res.r1 == (R1_IDLE | R1_ILLEGAL_CMD)) {
                legacy = true;
                cmd55_failures = 0;
            } else if (res.r1 != 0 && res.r1 != R1_IDLE) {
                cmd55_failures++;
                if (res.r1 == 0xFF) {
                    s->cmd55_no_reply++;
                    s->stage = "CMD55 no reply";
                } else {
                    s->cmd55_rejected++;
                    s->stage = "CMD55 rejected";
                }
            } else {
                cmd55_failures = 0;
            }

            if (!legacy && cmd55_failures > 0) {
                if (cmd55_failures >= SD_CMD55_RETRY_LIMIT) {
                    if (*reinits >= SD_INIT_REINIT_LIMIT ||
                        _elapsed_us(s, start_us) >= SD_INIT_TIMEOUT_US)
                        return SD_TIMEOUT;
                    (*reinits)++;
                    s->reinit_count = *reinits;
                    s->stage = "reinit";
                    _deselect(s);
                    _flush(s, 10);
                    _sleep_ms(s, SD_CMD55_RETRY_DELAY_MS);
                    if (_card_removed_during_init(s)) {
                        s->stage = "card removed";
                        return SD_NOCARD;
                    }
                    *need_reinit = true;
                    return SD_TIMEOUT;
                }
                _sleep_ms(s, SD_CMD55_RETRY_DELAY_MS);
                if (_elapsed_us(s, start_us) >= SD_INIT_TIMEOUT_US) return SD_TIMEOUT;
                continue;
            }
        }

        s->stage = legacy ? "CMD1" : "ACMD41";
        if (!_select(s)) {
            s->stage = legacy ? "CMD1 busy" : "ACMD41 busy";
            return SD_TIMEOUT;
        }
        sd_cmd_result_t res = _cmd(s, legacy ? CMD1 : ACMD41, is_v2 ? 0x40000000u : 0);
        _deselect(s);
        if (!res.sent) {
            s->stage = legacy ? "CMD1 busy" : "ACMD41 busy";
            return SD_TIMEOUT;
        }
        if (res.r1 == 0) return SD_OK;
        if (res.r1 != R1_IDLE) return SD_ERROR;
        if (_elapsed_us(s, start_us) >= SD_INIT_TIMEOUT_US) return SD_TIMEOUT;
        _sleep_ms(s, 2);
    }
}

sd_result_t sd_core_init(sd_state_t *s, const sd_io_t *io) {
    if (!s || !io || !io->xchg || !io->set_cs) return SD_ERROR;
    s->io = io;
    if (s->inited) return SD_OK;
    s->init_attempts++;
    s->reinit_count = 0;
    s->stage = "start";

    bool inserted_hint = true;
    if (io->card_present) {
        int detected_count = 0;
        for (int d = 0; d < 3; d++) {
            if (io->card_present(io->ctx)) detected_count++;
            _sleep_ms(s, 10);
        }
        inserted_hint = detected_count >= 2;
    }
    s->inserted_hint = inserted_hint;

    if (io->begin) io->begin(io->ctx);
    _set_cs(s, true);
    _delay_us(s, 5);
    _sleep_ms(s, 2);
    _flush(s, 10);

    uint32_t start = _time_us(s);
    bool is_v2 = false;
    unsigned reinits = 0;
    sd_result_t result;
    for (;;) {
        result = _identify_card(s, inserted_hint, &is_v2);
        if (result != SD_OK) return result;
        bool need_reinit = false;
        result = _wait_app_ready(s, is_v2, start, &reinits, &need_reinit);
        if (result == SD_OK) break;
        if (!need_reinit) return result;
    }

    s->sdhc = false;
    if (is_v2) {
        if (_card_removed_during_init(s)) {
            s->stage = "card removed";
            return SD_NOCARD;
        }
        s->stage = "CMD58";
        if (!_select(s)) {
            s->stage = "CMD58 busy";
            return SD_TIMEOUT;
        }
        sd_cmd_result_t res = _cmd(s, CMD58, 0);
        if (!res.sent) {
            _deselect(s);
            s->stage = "CMD58 busy";
            return SD_TIMEOUT;
        }
        uint8_t ocr[4];
        _spi_read(s, ocr, 4);
        _deselect(s);
        if (res.r1 != 0 || !(ocr[0] & 0x80)) return SD_ERROR;
        s->sdhc = (ocr[0] & 0x40) != 0;
    }

    if (!s->sdhc) {
        s->stage = "CMD16";
        if (!_select(s)) {
            s->stage = "CMD16 busy";
            return SD_TIMEOUT;
        }
        sd_cmd_result_t res = _cmd(s, CMD16, 512);
        if (!res.sent) {
            _deselect(s);
            s->stage = "CMD16 busy";
            return SD_TIMEOUT;
        }
        _deselect(s);
        if (res.r1 != 0) return SD_ERROR;
    }

    s->stage = "ready";
    s->inited = true;
    return SD_OK;
}

sd_result_t sd_core_read_block(sd_state_t *s, uint32_t lba, uint8_t *buf) {
    if (!s || !s->io || !buf) return SD_ERROR;
    for (int attempt = 0; attempt < 3; attempt++) {
        if (!s->inited) {
            sd_result_t init_r = sd_core_init(s, s->io);
            if (init_r != SD_OK) return init_r;
        }
        if (_card_absent(s)) {
            s->inited = false;
            s->stage = "card removed";
            return SD_NOCARD;
        }

        uint32_t addr = s->sdhc ? lba : lba * 512u;

        if (!_select(s)) {
            s->inited = false;
            s->stage = "read busy";
            continue;
        }
        sd_cmd_result_t res = _cmd(s, CMD17, addr);
        if (!res.sent) {
            _deselect(s);
            s->inited = false;
            s->stage = "read busy";
            continue;
        }
        if (res.r1 != 0) {
            _deselect(s);
            s->inited = false;
            s->stage = "read rejected";
            continue;
        }

        int tok_ok = 0;
        for (int i = 0; i < SD_READ_TIMEOUT; i++) {
            if (i > 0 && (unsigned)i % SD_WATCHDOG_POLLS == 0) _watchdog(s);
            if ((unsigned)i % 256u == 0 && _card_absent(s)) {
                _deselect(s);
                s->inited = false;
                s->stage = "card removed";
                return SD_NOCARD;
            }
            uint8_t tok = _xchg(s, 0xFF);
            if (tok == DATA_START_TOKEN) {
                tok_ok = 1;
                break;
            }
            _delay_us(s, 2);
        }
        if (!tok_ok) {
            _deselect(s);
            s->inited = false;
            s->stage = "read timeout";
            continue;
        }

        _spi_read(s, buf, 512);
        uint8_t crc_hi = _xchg(s, 0xFF);
        uint8_t crc_lo = _xchg(s, 0xFF);
        _deselect(s);

        uint16_t received_crc = (uint16_t)((crc_hi << 8) | crc_lo);
        uint16_t computed_crc = _crc16(buf, 512);
        if (received_crc != computed_crc) {
            s->inited = false;
            continue;
        }
        return SD_OK;
    }
    return SD_TIMEOUT;
}

sd_result_t sd_core_write_block(sd_state_t *s, uint32_t lba, const uint8_t *buf) {
    if (!s || !s->io || !buf) return SD_ERROR;
    if (!s->inited) {
        sd_result_t init_r = sd_core_init(s, s->io);
        if (init_r != SD_OK) return init_r;
    }
    if (_card_absent(s)) {
        s->inited = false;
        s->stage = "card removed";
        return SD_NOCARD;
    }

    uint32_t addr = s->sdhc ? lba : lba * 512u;

    if (!_select(s)) {
        s->inited = false;
        s->stage = "write busy";
        return SD_TIMEOUT;
    }
    sd_cmd_result_t res = _cmd(s, CMD24, addr);
    if (!res.sent) {
        _deselect(s);
        s->inited = false;
        s->stage = "write busy";
        return SD_TIMEOUT;
    }
    if (res.r1 != 0) {
        _deselect(s);
        s->inited = false;
        s->stage = "write rejected";
        return SD_ERROR;
    }
    if (_card_absent(s)) {
        _deselect(s);
        s->inited = false;
        s->stage = "card removed";
        return SD_NOCARD;
    }

    _xchg(s, 0xFF);
    _xchg(s, DATA_START_TOKEN);
    for (int i = 0; i < 512; i++)
        _xchg(s, buf[i]);
    uint16_t crc = _crc16(buf, 512);
    _xchg(s, (uint8_t)(crc >> 8));
    _xchg(s, (uint8_t)crc);

    uint8_t resp = _xchg(s, 0xFF) & 0x1F;
    if (resp != DATA_ACCEPT_TOKEN) {
        _deselect(s);
        s->inited = false;
        s->stage = "write rejected";
        return SD_ERROR;
    }

    int done = _wait_ready(s, SD_WRITE_TIMEOUT);
    _deselect(s);
    if (!done) {
        s->inited = false;
        s->stage = "write timeout";
        return SD_TIMEOUT;
    }
    return SD_OK;
}
