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
    int recover_calls;
    bool recover_result;
} fake_io_t;

static int fake_read(void *ctx, uint16_t *raw) {
    fake_io_t *f = (fake_io_t *)ctx;
    f->read_calls++;
    if (f->count <= 0) return -1;
    int i = f->cursor < f->count ? f->cursor : f->count - 1;
    if (f->cursor < f->count - 1) f->cursor++;
    if (f->reply[i].rc != 0) return f->reply[i].rc;
    if (raw) *raw = f->reply[i].raw;
    return 0;
}

static bool fake_recover(void *ctx) {
    fake_io_t *f = (fake_io_t *)ctx;
    f->recover_calls++;
    return f->recover_result;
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

    /* keyboard.h-style Ctrl events at keycode 0xA5. */
    fake_reply(&f, 0, RAW_PRESS(0xA5));
    CHECK_EQ(kbd_core_poll(&s, &io, 60, false), -1);
    fake_reply(&f, 0, RAW_PRESS('C'));
    CHECK_EQ(kbd_core_poll(&s, &io, 70, false), 3);
    fake_reply(&f, 0, RAW_RELEASE(0xA5));
    CHECK_EQ(kbd_core_poll(&s, &io, 80, false), -1);
    fake_reply(&f, 0, RAW_PRESS('C'));
    CHECK_EQ(kbd_core_poll(&s, &io, 90, false), 'C');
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

void test_kbd_core(void) {
    test_repeated_bus_reset();
    test_press_edge_and_repeat();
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
