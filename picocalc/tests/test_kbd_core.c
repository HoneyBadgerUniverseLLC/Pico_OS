/*
 * test_kbd_core.c — keyboard event, retry, recovery and repeat behavior.
 *
 * The fake transport injects NACKs, timeouts and raw controller values so the
 * real state machine runs without the Pico SDK or I2C hardware.
 */

#include "core/kbd_core.h"
#include "test_util.h"

#include <string.h>

#define RAW_KEY(code, status) ((uint16_t)(((uint16_t)(uint8_t)(code) << 8) | (uint8_t)(status)))
#define RAW_PRESS(code) RAW_KEY(code, KBD_CORE_STAT_PRESSED)
#define RAW_RELEASE(code) RAW_KEY(code, 0)

typedef struct {
    int rc;
    uint16_t raw;
} reply_t;

typedef struct {
    reply_t reply[4];
    int count;
    int cursor;
    int read_calls;
    reply_t bat_reply[4];
    int bat_count;
    int bat_cursor;
    int bat_calls;
    reply_t write_reply[8];
    int write_count;
    int write_cursor;
    int write_calls;
    uint8_t write_log_reg[16];
    uint8_t write_log_val[16];
    int recover_calls;
    bool recover_result;
} fake_io_t;

static int fake_read_script(reply_t *replies, int count, int *calls, int *cursor, uint16_t *raw) {
    (*calls)++;
    if (count <= 0) return -1;
    int i = *cursor < count ? *cursor : count - 1;
    if (*cursor < count - 1) (*cursor)++;
    if (replies[i].rc != 0) return replies[i].rc;
    if (raw) *raw = replies[i].raw;
    return 0;
}

static int fake_read(void *ctx, uint16_t *raw) {
    fake_io_t *f = (fake_io_t *)ctx;
    return fake_read_script(f->reply, f->count, &f->read_calls, &f->cursor, raw);
}

static int fake_read_battery(void *ctx, uint16_t *raw) {
    fake_io_t *f = (fake_io_t *)ctx;
    return fake_read_script(f->bat_reply, f->bat_count, &f->bat_calls, &f->bat_cursor, raw);
}

static int fake_write_reg(void *ctx, uint8_t reg, uint8_t value) {
    fake_io_t *f = (fake_io_t *)ctx;
    int n = f->write_calls;
    if (n < (int)(sizeof f->write_log_reg / sizeof f->write_log_reg[0])) {
        f->write_log_reg[n] = reg;
        f->write_log_val[n] = value;
    }
    f->write_calls++;
    if (f->write_count <= 0) return -1;
    int i = f->write_cursor < f->write_count ? f->write_cursor : f->write_count - 1;
    if (f->write_cursor < f->write_count - 1) f->write_cursor++;
    return f->write_reply[i].rc;
}

static bool fake_recover(void *ctx) {
    fake_io_t *f = (fake_io_t *)ctx;
    f->recover_calls++;
    return f->recover_result;
}

static kbd_io_t fake_io_for(fake_io_t *f) {
    kbd_io_t io = {
        .read = fake_read,
        .read_battery = fake_read_battery,
        .write_reg = fake_write_reg,
        .recover = fake_recover,
        .ctx = f,
    };
    return io;
}

static void fake_script_bat(fake_io_t *f, int count, int rc, uint16_t raw) {
    f->bat_count = count;
    f->bat_cursor = 0;
    f->bat_calls = 0;
    for (int i = 0; i < count && i < 4; i++) {
        f->bat_reply[i].rc = rc;
        f->bat_reply[i].raw = raw;
    }
}

static void fake_script_writes(fake_io_t *f, int count, int rc0, int rc1, int rc2) {
    f->write_count = count;
    f->write_cursor = 0;
    f->write_calls = 0;
    int rcs[3] = {rc0, rc1, rc2};
    for (int i = 0; i < count && i < 8; i++) {
        f->write_reply[i].rc = i < 3 ? rcs[i] : rc2;
    }
}

/* Replace the script with one reply that repeats forever. */
static void fake_reply(fake_io_t *f, int rc, uint16_t raw) {
    int recover_calls = f->recover_calls;
    bool recover_result = f->recover_result;
    memset(f, 0, sizeof *f);
    f->count = 1;
    f->reply[0].rc = rc;
    f->reply[0].raw = raw;
    f->recover_calls = recover_calls;
    f->recover_result = recover_result;
}

static void test_press_edge_and_repeat(void) {
    fake_io_t f = {0};
    kbd_state_t s;
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_core_reset(&s);
    CHECK(kbd_core_controller_ok(&s));
    CHECK_EQ(kbd_core_transport_errors(&s), 0);

    fake_reply(&f, 0, RAW_PRESS('A'));
    CHECK_EQ(kbd_core_poll(&s, &io, 0, false), 'A');
    CHECK_EQ(f.read_calls, 1);
    CHECK_EQ(kbd_core_poll(&s, &io, 10, false), -1);
    CHECK_EQ(kbd_core_repeat(&s, 400), -1);
    CHECK_EQ(kbd_core_poll(&s, &io, 500, false), -1);
    CHECK_EQ(kbd_core_repeat(&s, 500), 'A');
    CHECK_EQ(kbd_core_repeat(&s, 550), -1);
    CHECK_EQ(kbd_core_poll(&s, &io, 600, false), -1);
    CHECK_EQ(kbd_core_repeat(&s, 600), 'A');

    /* The controller reports a zero status byte once the key is released. */
    fake_reply(&f, 0, RAW_RELEASE('A'));
    CHECK_EQ(kbd_core_poll(&s, &io, 700, false), -1);
    CHECK_EQ(kbd_core_repeat(&s, 900), -1);

    /* A new press fires immediately. */
    fake_reply(&f, 0, RAW_PRESS('A'));
    CHECK_EQ(kbd_core_poll(&s, &io, 1000, false), 'A');
}

static void test_missing_release_stops_repeat(void) {
    fake_io_t f = {0};
    kbd_state_t s;
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_core_reset(&s);

    fake_reply(&f, 0, RAW_PRESS('B'));
    CHECK_EQ(kbd_core_poll(&s, &io, 0, false), 'B');

    /* The release event is lost and the register simply reads zero. */
    fake_reply(&f, 0, 0);
    CHECK_EQ(kbd_core_poll(&s, &io, 100, false), -1);
    CHECK_EQ(kbd_core_repeat(&s, 1000), -1);
    CHECK_EQ(kbd_core_repeat(&s, 2000), -1);

    /* Pressing the key again must fire a fresh event. */
    fake_reply(&f, 0, RAW_PRESS('B'));
    CHECK_EQ(kbd_core_poll(&s, &io, 2100, false), 'B');
}

static void test_transport_retry(void) {
    fake_io_t f = {0};
    kbd_state_t s;
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_core_reset(&s);

    f.count = 2;
    f.reply[0].rc = -1;
    f.reply[1].rc = 0;
    f.reply[1].raw = RAW_PRESS('C');

    CHECK_EQ(kbd_core_poll(&s, &io, 0, false), 'C');
    CHECK_EQ(f.read_calls, 2);
    CHECK_EQ(f.recover_calls, 0);
    CHECK(kbd_core_controller_ok(&s));
    CHECK_EQ(kbd_core_transport_errors(&s), 0);
}

static void test_fault_and_recovery_throttle(void) {
    fake_io_t f = {0};
    kbd_state_t s;
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_core_reset(&s);
    f.recover_result = false;

    fake_reply(&f, -2, 0);
    CHECK_EQ(kbd_core_poll(&s, &io, 0, false), -1);
    CHECK_EQ(f.read_calls, KBD_CORE_READ_ATTEMPTS);
    CHECK_EQ(f.recover_calls, 1);
    CHECK(!kbd_core_controller_ok(&s));
    CHECK_EQ(kbd_core_transport_errors(&s), 1);
    CHECK_EQ(kbd_core_repeat(&s, 10), -1);

    /* A second failure inside the interval must not reset the bus again. */
    CHECK_EQ(kbd_core_poll(&s, &io, 100, false), -1);
    CHECK_EQ(f.read_calls, 2 * KBD_CORE_READ_ATTEMPTS);
    CHECK_EQ(f.recover_calls, 1);
    CHECK_EQ(kbd_core_transport_errors(&s), 2);

    CHECK_EQ(kbd_core_poll(&s, &io, KBD_CORE_RECOVER_INTERVAL_MS, false), -1);
    CHECK_EQ(f.recover_calls, 2);

    /* A successful read clears the fault and the consecutive counter. */
    fake_reply(&f, 0, RAW_PRESS('D'));
    CHECK_EQ(kbd_core_poll(&s, &io, 300, false), 'D');
    CHECK(kbd_core_controller_ok(&s));
    CHECK_EQ(kbd_core_transport_errors(&s), 0);
}

static void test_recovery_suppresses_held_key(void) {
    fake_io_t f = {0};
    kbd_state_t s;
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_core_reset(&s);
    f.recover_result = true;

    fake_reply(&f, 0, RAW_PRESS('E'));
    CHECK_EQ(kbd_core_poll(&s, &io, 0, false), 'E');

    fake_reply(&f, -1, 0);
    CHECK_EQ(kbd_core_poll(&s, &io, 600, false), -1);
    CHECK_EQ(f.recover_calls, 1);
    CHECK(kbd_core_controller_ok(&s));

    /* The key that was held across the reset is swallowed, not repeated. */
    fake_reply(&f, 0, RAW_PRESS('E'));
    CHECK_EQ(kbd_core_poll(&s, &io, 700, false), -1);
    CHECK_EQ(kbd_core_poll(&s, &io, 710, false), -1);
    CHECK_EQ(kbd_core_repeat(&s, 800), -1);

    /* Once released, the same key is a fresh press. */
    fake_reply(&f, 0, RAW_RELEASE('E'));
    CHECK_EQ(kbd_core_poll(&s, &io, 900, false), -1);
    fake_reply(&f, 0, RAW_PRESS('E'));
    CHECK_EQ(kbd_core_poll(&s, &io, 1000, false), 'E');
}

static void test_ctrl_variants(void) {
    fake_io_t f = {0};
    kbd_state_t s;
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_core_reset(&s);

    fake_reply(&f, 0, KBD_CORE_CTRL_HELD);
    CHECK_EQ(kbd_core_poll(&s, &io, 0, false), -1);
    fake_reply(&f, 0, RAW_PRESS('A'));
    CHECK_EQ(kbd_core_poll(&s, &io, 10, false), 1);
    fake_reply(&f, 0, RAW_PRESS('Z'));
    CHECK_EQ(kbd_core_poll(&s, &io, 20, false), 26);
    fake_reply(&f, 0, RAW_PRESS(']'));
    CHECK_EQ(kbd_core_poll(&s, &io, 30, false), 0x1D);
    CHECK_EQ(kbd_core_repeat(&s, 900), -1);

    fake_reply(&f, 0, KBD_CORE_CTRL_RELEASE);
    CHECK_EQ(kbd_core_poll(&s, &io, 40, false), -1);
    fake_reply(&f, 0, RAW_PRESS('A'));
    CHECK_EQ(kbd_core_poll(&s, &io, 50, false), 'A');

    /* keyboard.h-style Ctrl events at keycode 0xA5, including status 2. */
    fake_reply(&f, 0, RAW_PRESS(0xA5));
    CHECK_EQ(kbd_core_poll(&s, &io, 60, false), -1);
    fake_reply(&f, 0, RAW_PRESS('C'));
    CHECK_EQ(kbd_core_poll(&s, &io, 70, false), 3);
    fake_reply(&f, 0, RAW_RELEASE(0xA5));
    CHECK_EQ(kbd_core_poll(&s, &io, 80, false), -1);
    fake_reply(&f, 0, RAW_PRESS('C'));
    CHECK_EQ(kbd_core_poll(&s, &io, 90, false), 'C');

    fake_reply(&f, 0, RAW_KEY(0xA5, 2));
    CHECK_EQ(kbd_core_poll(&s, &io, 100, false), -1);
    fake_reply(&f, 0, RAW_PRESS('X'));
    CHECK_EQ(kbd_core_poll(&s, &io, 110, false), 24);
    fake_reply(&f, 0, RAW_KEY(0xA5, 0));
    CHECK_EQ(kbd_core_poll(&s, &io, 120, false), -1);
    fake_reply(&f, 0, RAW_PRESS('X'));
    CHECK_EQ(kbd_core_poll(&s, &io, 130, false), 'X');

    /* Shift arrives as an upper-case keycode without Ctrl held. */
    fake_reply(&f, 0, RAW_PRESS('Q'));
    CHECK_EQ(kbd_core_poll(&s, &io, 140, false), 'Q');
}

static void test_key_mapping(void) {
    fake_io_t f = {0};
    kbd_state_t s;
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_core_reset(&s);

    fake_reply(&f, 0, RAW_PRESS(0xB1)); /* Esc */
    CHECK_EQ(kbd_core_poll(&s, &io, 0, false), 27);
    fake_reply(&f, 0, RAW_PRESS(0xD0)); /* Break (Shift+Esc) */
    CHECK_EQ(kbd_core_poll(&s, &io, 10, false), 3);
    CHECK_EQ(kbd_core_poll(&s, &io, 20, true), 0x1D);
    fake_reply(&f, 0, RAW_PRESS(0xB4)); /* Left normalizes to the Down ABI */
    CHECK_EQ(kbd_core_poll(&s, &io, 30, false), 0xB6);
    fake_reply(&f, 0, RAW_PRESS(0xB6));
    CHECK_EQ(kbd_core_poll(&s, &io, 40, false), 0xB4);
    fake_reply(&f, 0, RAW_PRESS(0xB5));
    CHECK_EQ(kbd_core_poll(&s, &io, 50, false), 0xB5);
    fake_reply(&f, 0, RAW_PRESS(0xB7));
    CHECK_EQ(kbd_core_poll(&s, &io, 60, false), 0xB7);

    /* Unknown codes produce no phantom key and do not disturb the next one. */
    fake_reply(&f, 0, RAW_PRESS(0x80));
    CHECK_EQ(kbd_core_poll(&s, &io, 70, false), -1);
    fake_reply(&f, 0, RAW_PRESS(0));
    CHECK_EQ(kbd_core_poll(&s, &io, 80, false), -1);
    fake_reply(&f, 0, RAW_PRESS('Q'));
    CHECK_EQ(kbd_core_poll(&s, &io, 90, false), 'Q');
}

static void test_hold_timeout_pauses_repeat(void) {
    fake_io_t f = {0};
    kbd_state_t s;
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_core_reset(&s);

    fake_reply(&f, 0, RAW_PRESS('H'));
    CHECK_EQ(kbd_core_poll(&s, &io, 0, false), 'H');

    /* A long blocking operation means no recent hold confirmation. */
    CHECK_EQ(kbd_core_repeat(&s, KBD_CORE_HOLD_TIMEOUT_MS + 1), -1);
    CHECK_EQ(kbd_core_poll(&s, &io, 950, false), -1);
    CHECK_EQ(kbd_core_repeat(&s, 950), 'H');
    CHECK_EQ(kbd_core_repeat(&s, 1000), -1);
    CHECK_EQ(kbd_core_repeat(&s, 1050), 'H');
}

static void test_fault_suppresses_repeat(void) {
    fake_io_t f = {0};
    kbd_state_t s;
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_core_reset(&s);
    f.recover_result = false;

    fake_reply(&f, 0, RAW_PRESS('M'));
    CHECK_EQ(kbd_core_poll(&s, &io, 0, false), 'M');

    fake_reply(&f, -1, 0);
    CHECK_EQ(kbd_core_poll(&s, &io, 100, false), -1);
    CHECK_EQ(kbd_core_repeat(&s, 200), -1);

    /* A key held across the failed reset is still swallowed when the bus
     * answers, then repeat resumes from a fresh press after release. */
    fake_reply(&f, 0, RAW_PRESS('M'));
    CHECK_EQ(kbd_core_poll(&s, &io, 700, false), -1);
    fake_reply(&f, 0, RAW_RELEASE('M'));
    CHECK_EQ(kbd_core_poll(&s, &io, 710, false), -1);
    fake_reply(&f, 0, RAW_PRESS('M'));
    CHECK_EQ(kbd_core_poll(&s, &io, 800, false), 'M');
    CHECK_EQ(kbd_core_poll(&s, &io, 1300, false), -1);
    CHECK_EQ(kbd_core_repeat(&s, 1300), 'M');
}

static void test_release_event_and_clear(void) {
    fake_io_t f = {0};
    kbd_state_t s;
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_core_reset(&s);

    fake_reply(&f, 0, RAW_PRESS('K'));
    CHECK_EQ(kbd_core_poll(&s, &io, 0, false), 'K');
    fake_reply(&f, 0, RAW_RELEASE('K'));
    CHECK_EQ(kbd_core_poll(&s, &io, 100, false), -1);
    CHECK_EQ(kbd_core_repeat(&s, 800), -1);

    fake_reply(&f, 0, RAW_PRESS('L'));
    CHECK_EQ(kbd_core_poll(&s, &io, 900, false), 'L');
    kbd_core_clear_repeat(&s);
    CHECK_EQ(kbd_core_repeat(&s, 1000), -1);
    CHECK_EQ(kbd_core_poll(&s, &io, 1100, false), 'L');
}

static void test_repeat_wraps(void) {
    fake_io_t f = {0};
    kbd_state_t s;
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_core_reset(&s);

    uint32_t press_ms = 0xFFFFFE00u;
    fake_reply(&f, 0, RAW_PRESS('N'));
    CHECK_EQ(kbd_core_poll(&s, &io, press_ms, false), 'N');
    CHECK_EQ(kbd_core_poll(&s, &io, press_ms + 510u, false), -1);
    CHECK_EQ(kbd_core_repeat(&s, press_ms + 520u), 'N');
    CHECK_EQ(kbd_core_repeat(&s, press_ms + 550u), -1);
}

static void test_transport_note(void) {
    kbd_state_t s;
    kbd_core_reset(&s);
    CHECK(kbd_core_controller_ok(&s));

    kbd_core_note_transport(&s, false);
    CHECK(!kbd_core_controller_ok(&s));
    CHECK_EQ(kbd_core_transport_errors(&s), 1);
    kbd_core_note_transport(&s, false);
    CHECK_EQ(kbd_core_transport_errors(&s), 2);
    kbd_core_note_transport(&s, true);
    CHECK(kbd_core_controller_ok(&s));
    CHECK_EQ(kbd_core_transport_errors(&s), 0);
    CHECK_EQ(kbd_core_recoveries(&s), 0);
}

static void test_repeated_bus_reset(void) {
    fake_io_t f = {.recover_result = true};
    kbd_io_t io = {.read = fake_read, .recover = fake_recover, .ctx = &f};
    kbd_state_t s;
    kbd_core_reset(&s);
    fake_reply(&f, 0, RAW_PRESS(13));
    CHECK_EQ(kbd_core_poll(&s, &io, 0, false), 13);
    fake_reply(&f, -1, 0);
    s.failed_polls = UINT32_MAX;
    CHECK_EQ(kbd_core_poll(&s, &io, 1, false), -1);
    CHECK_EQ(s.failed_polls, UINT32_MAX);
    CHECK_EQ(kbd_core_poll(&s, &io, 501, false), -1);
    CHECK_EQ(f.recover_calls, 2);
    fake_reply(&f, 0, RAW_PRESS(13));
    CHECK_EQ(kbd_core_poll(&s, &io, 502, false), -1);
    fake_reply(&f, 0, 0);
    CHECK_EQ(kbd_core_poll(&s, &io, 503, false), -1);
    fake_reply(&f, 0, RAW_PRESS(13));
    CHECK_EQ(kbd_core_poll(&s, &io, 504, false), 13);
}

#define RAW_BATTERY(pct, charging)                                                                 \
    ((uint16_t)((uint16_t)(uint8_t)((pct) | ((charging) ? 0x80 : 0)) << 8))

static void test_battery_read_and_decode(void) {
    bool charging = true;
    CHECK_EQ(kbd_core_battery_decode(0x640B, &charging), 100);
    CHECK(!charging);
    CHECK_EQ(kbd_core_battery_decode(0xE40B, &charging), 100);
    CHECK(charging);
    CHECK_EQ(kbd_core_battery_decode(0x7800, &charging), 100);
    CHECK(!charging);
    CHECK_EQ(kbd_core_battery_decode(0x0000, &charging), 0);
    CHECK(!charging);

    fake_io_t f = {0};
    kbd_io_t io = fake_io_for(&f);
    kbd_state_t s;
    kbd_core_reset(&s);
    fake_script_bat(&f, 1, 0, RAW_BATTERY(42, false));
    charging = true;
    CHECK_EQ(kbd_core_read_battery(&s, &io, 0, &charging), 42);
    CHECK(!charging);
    CHECK_EQ(f.bat_calls, 1);
    CHECK_EQ(f.recover_calls, 0);
    CHECK(kbd_core_controller_ok(&s));
}

static void test_battery_fault_recovery(void) {
    fake_io_t f = {0};
    kbd_io_t io = fake_io_for(&f);
    kbd_state_t s;
    kbd_core_reset(&s);

    /* One transient NACK is retried without resetting the controller. */
    f.bat_count = 2;
    f.bat_reply[0].rc = -1;
    f.bat_reply[1].rc = 0;
    f.bat_reply[1].raw = RAW_BATTERY(42, false);
    bool charging = true;
    CHECK_EQ(kbd_core_read_battery(&s, &io, 0, &charging), 42);
    CHECK_EQ(f.bat_calls, 2);
    CHECK_EQ(f.recover_calls, 0);
    CHECK(!charging);
    CHECK(kbd_core_controller_ok(&s));

    /* Persistent failure resets once, then retries and reports charging. */
    fake_io_t g = {0};
    kbd_io_t gio = fake_io_for(&g);
    kbd_state_t t;
    kbd_core_reset(&t);
    g.recover_result = true;
    g.bat_count = 3;
    g.bat_reply[0].rc = -2;
    g.bat_reply[1].rc = -1;
    g.bat_reply[2].rc = 0;
    g.bat_reply[2].raw = RAW_BATTERY(100, true);
    charging = false;
    CHECK_EQ(kbd_core_read_battery(&t, &gio, 1000, &charging), 100);
    CHECK(charging);
    CHECK_EQ(g.bat_calls, 3);
    CHECK_EQ(g.recover_calls, 1);
    CHECK_EQ(kbd_core_recoveries(&t), 1);
    CHECK_EQ(kbd_core_transport_errors(&t), 1);
    CHECK(kbd_core_controller_ok(&t));

    /* Failed recovery leaves the charging flag clear and returns unavailable. */
    fake_io_t h = {0};
    kbd_io_t hio = fake_io_for(&h);
    kbd_state_t u;
    kbd_core_reset(&u);
    h.recover_result = false;
    fake_script_bat(&h, 1, -1, 0);
    charging = true;
    CHECK_EQ(kbd_core_read_battery(&u, &hio, 0, &charging), -1);
    CHECK(!charging);
    CHECK_EQ(h.bat_calls, 2);
    CHECK_EQ(h.recover_calls, 1);
    CHECK(!kbd_core_controller_ok(&u));
    CHECK_EQ(kbd_core_transport_errors(&u), 1);

    /* Key and battery transfers share the recovery throttle. */
    fake_io_t j = {0};
    kbd_io_t jio = fake_io_for(&j);
    kbd_state_t v;
    kbd_core_reset(&v);
    j.recover_result = false;
    j.count = 1;
    j.reply[0].rc = -1;
    fake_script_bat(&j, 1, -1, 0);
    CHECK_EQ(kbd_core_poll(&v, &jio, 0, false), -1);
    CHECK_EQ(j.recover_calls, 1);
    CHECK_EQ(kbd_core_read_battery(&v, &jio, 100, &charging), -1);
    CHECK_EQ(j.recover_calls, 1);
    CHECK_EQ(j.bat_calls, 2);
    CHECK_EQ(kbd_core_read_battery(&v, &jio, 250, &charging), -1);
    CHECK_EQ(j.recover_calls, 2);
}

static void test_backlight_fault_recovery(void) {
    fake_io_t f = {0};
    kbd_io_t io = fake_io_for(&f);
    kbd_state_t s;
    kbd_core_reset(&s);
    uint8_t applied = 7;

    fake_script_writes(&f, 1, 0, 0, 0);
    CHECK(kbd_core_set_backlight(&s, &io, 0, 255, &applied));
    CHECK_EQ(applied, 255);
    CHECK_EQ(f.write_calls, 2);
    CHECK_EQ(f.write_log_reg[0], KBD_CORE_REG_LCD_BKLT);
    CHECK_EQ(f.write_log_val[0], 240);
    CHECK_EQ(f.write_log_reg[1], KBD_CORE_REG_KBD_BKLT);
    CHECK_EQ(f.write_log_val[1], 255);

    fake_script_writes(&f, 1, 0, 0, 0);
    CHECK(kbd_core_set_backlight(&s, &io, 0, 5, &applied));
    CHECK_EQ(applied, 5);
    CHECK_EQ(f.write_log_val[0], 16);
    CHECK_EQ(f.write_log_val[1], 5);

    fake_script_writes(&f, 1, 0, 0, 0);
    CHECK(kbd_core_set_backlight(&s, &io, 0, 0, &applied));
    CHECK_EQ(applied, 0);
    CHECK_EQ(f.write_log_val[0], 0);
    CHECK_EQ(f.write_log_val[1], 0);

    /* A failed write leaves the last accepted brightness untouched. */
    fake_io_t g = {0};
    kbd_io_t gio = fake_io_for(&g);
    kbd_state_t t;
    kbd_core_reset(&t);
    g.recover_result = false;
    fake_script_writes(&g, 1, -1, -1, -1);
    applied = 180;
    CHECK(!kbd_core_set_backlight(&t, &gio, 1000, 50, &applied));
    CHECK_EQ(applied, 180);
    CHECK_EQ(g.write_calls, 2);
    CHECK_EQ(g.recover_calls, 1);

    /* One reset lets the LCD write retry and complete. */
    fake_io_t h = {0};
    kbd_io_t hio = fake_io_for(&h);
    kbd_state_t u;
    kbd_core_reset(&u);
    h.recover_result = true;
    fake_script_writes(&h, 3, -1, 0, 0);
    applied = 0;
    CHECK(kbd_core_set_backlight(&u, &hio, 0, 200, &applied));
    CHECK_EQ(applied, 200);
    CHECK_EQ(h.write_calls, 3);
    CHECK_EQ(h.recover_calls, 1);
    CHECK_EQ(kbd_core_recoveries(&u), 1);
    CHECK_EQ(h.write_log_reg[0], KBD_CORE_REG_LCD_BKLT);
    CHECK_EQ(h.write_log_reg[1], KBD_CORE_REG_LCD_BKLT);
    CHECK_EQ(h.write_log_reg[2], KBD_CORE_REG_KBD_BKLT);

    /* If only the keyboard backlight write succeeds, keep the old report. */
    fake_io_t j = {0};
    kbd_io_t jio = fake_io_for(&j);
    kbd_state_t v;
    kbd_core_reset(&v);
    j.recover_result = false;
    j.write_count = 2;
    j.write_reply[0].rc = -1;
    j.write_reply[1].rc = 0;
    applied = 123;
    CHECK(!kbd_core_set_backlight(&v, &jio, 0, 60, &applied));
    CHECK_EQ(applied, 123);
    CHECK_EQ(j.write_calls, 2);

    /* Repeated failures do not reset the controller more than once per gap. */
    fake_io_t k = {0};
    kbd_io_t kio = fake_io_for(&k);
    kbd_state_t w;
    kbd_core_reset(&w);
    k.recover_result = true;
    fake_script_writes(&k, 1, -1, -1, -1);
    applied = 77;
    CHECK(!kbd_core_set_backlight(&w, &kio, 0, 10, &applied));
    CHECK(!kbd_core_set_backlight(&w, &kio, 50, 10, &applied));
    CHECK(!kbd_core_set_backlight(&w, &kio, 100, 10, &applied));
    CHECK(!kbd_core_set_backlight(&w, &kio, 200, 10, &applied));
    CHECK(!kbd_core_set_backlight(&w, &kio, 250, 10, &applied));
    CHECK_EQ(k.recover_calls, 2);
    CHECK_EQ(applied, 77);
}

static void test_selftest_fault_recovery(void) {
    fake_io_t f = {0};
    kbd_io_t io = fake_io_for(&f);
    kbd_state_t s;
    kbd_diagnostic_t diag;
    kbd_core_reset(&s);
    f.count = 1;
    f.reply[0].rc = 0;
    f.reply[0].raw = RAW_PRESS('K');
    fake_script_bat(&f, 1, 0, RAW_BATTERY(75, false));
    CHECK(kbd_core_selftest(&s, &io, 0, true, &diag));
    CHECK(diag.initialized);
    CHECK(diag.controller_ok);
    CHECK(!diag.charging);
    CHECK_EQ(diag.key_raw, RAW_PRESS('K'));
    CHECK_EQ(diag.battery_raw, RAW_BATTERY(75, false));
    CHECK_EQ(diag.battery_percent, 75);
    CHECK_EQ(diag.failed_polls, 0);
    CHECK_EQ(diag.recoveries, 0);
    CHECK_EQ(f.read_calls, 1);
    CHECK_EQ(f.bat_calls, 1);

    fake_io_t g = {0};
    kbd_io_t gio = fake_io_for(&g);
    kbd_state_t t;
    kbd_core_reset(&t);
    g.recover_result = true;
    g.count = 2;
    g.reply[0].rc = -1;
    g.reply[1].rc = 0;
    g.reply[1].raw = RAW_PRESS('J');
    fake_script_bat(&g, 1, 0, RAW_BATTERY(100, true));
    CHECK(kbd_core_selftest(&t, &gio, 0, true, &diag));
    CHECK(diag.controller_ok);
    CHECK(diag.charging);
    CHECK_EQ(diag.key_raw, RAW_PRESS('J'));
    CHECK_EQ(diag.battery_percent, 100);
    CHECK_EQ(g.recover_calls, 1);
    CHECK_EQ(diag.recoveries, 1);
    CHECK_EQ(diag.failed_polls, 0);

    fake_io_t h = {0};
    kbd_io_t hio = fake_io_for(&h);
    kbd_state_t u;
    kbd_core_reset(&u);
    h.recover_result = true;
    h.count = 1;
    h.reply[0].rc = 0;
    h.reply[0].raw = RAW_PRESS('B');
    h.bat_count = 2;
    h.bat_reply[0].rc = -1;
    h.bat_reply[1].rc = 0;
    h.bat_reply[1].raw = RAW_BATTERY(80, false);
    CHECK(kbd_core_selftest(&u, &hio, 0, true, &diag));
    CHECK_EQ(diag.battery_percent, 80);
    CHECK_EQ(h.recover_calls, 1);
    CHECK_EQ(diag.recoveries, 1);

    fake_io_t j = {0};
    kbd_io_t jio = fake_io_for(&j);
    kbd_state_t v;
    kbd_core_reset(&v);
    j.recover_result = false;
    j.count = 1;
    j.reply[0].rc = -1;
    fake_script_bat(&j, 1, -1, 0);
    CHECK(!kbd_core_selftest(&v, &jio, 0, true, &diag));
    CHECK(diag.initialized);
    CHECK(!diag.controller_ok);
    CHECK_EQ(diag.key_raw, -1);
    CHECK_EQ(diag.battery_raw, -1);
    CHECK_EQ(diag.battery_percent, -1);
    CHECK(!diag.charging);
    CHECK_EQ(diag.failed_polls, 1);
    CHECK_EQ(diag.recoveries, 0);
    CHECK_EQ(j.recover_calls, 1);

    CHECK(!kbd_core_selftest(&v, &jio, 100, true, &diag));
    CHECK_EQ(j.recover_calls, 1);
    CHECK_EQ(diag.failed_polls, 2);
    j.recover_result = true;
    CHECK(!kbd_core_selftest(&v, &jio, 250, true, &diag));
    CHECK_EQ(j.recover_calls, 2);
    CHECK_EQ(diag.recoveries, 1);

    fake_io_t k = {0};
    kbd_io_t kio = fake_io_for(&k);
    kbd_state_t w;
    kbd_core_reset(&w);
    CHECK(!kbd_core_selftest(&w, &kio, 0, false, &diag));
    CHECK(!diag.initialized);
    CHECK_EQ(k.read_calls, 0);
    CHECK_EQ(k.bat_calls, 0);
}

void test_kbd_core(void) {
    test_repeated_bus_reset();
    test_press_edge_and_repeat();
    test_battery_read_and_decode();
    test_battery_fault_recovery();
    test_backlight_fault_recovery();
    test_selftest_fault_recovery();
    test_missing_release_stops_repeat();
    test_transport_retry();
    test_fault_and_recovery_throttle();
    test_recovery_suppresses_held_key();
    test_ctrl_variants();
    test_key_mapping();
    test_hold_timeout_pauses_repeat();
    test_fault_suppresses_repeat();
    test_release_event_and_clear();
    test_repeat_wraps();
    test_transport_note();
}
