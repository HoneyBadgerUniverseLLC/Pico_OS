/*
 * test_app_lifecycle.c — repeated launch/exit cycles for host-testable apps.
 *
 * Each cycle checks that the app returned, consumed its scripted input, gave
 * back fullscreen and more-mode ownership, and restored the LCD cursor state.
 */
#include "apps/app_internal.h"
#include "fat.h"
#include "lcd.h"
#include "mock_apps.h"
#include "mock_lcd.h"
#include "pipe.h"
#include "syscall.h"
#include "test_sd.h"
#include "test_util.h"
#include "ui/ui.h"

#include <string.h>

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define LIFECYCLE_ASAN 1
#endif
#endif
#ifdef __SANITIZE_ADDRESS__
#ifndef LIFECYCLE_ASAN
#define LIFECYCLE_ASAN 1
#endif
#endif
#ifdef LIFECYCLE_ASAN
#include <sanitizer/allocator_interface.h>
#endif

#define LIFECYCLE_CYCLES 25

static size_t _cycle_baseline_bytes;

static size_t live_allocated_bytes(void) {
#ifdef LIFECYCLE_ASAN
    return __sanitizer_get_current_allocated_bytes();
#else
    return 0;
#endif
}

static void reset_env(void) {
    test_sd_format();
    CHECK_EQ(fat_mount(), FAT_OK);
    mock_apps_reset();
    mock_lcd_reset();
    ui_set_fullscreen(false);
    _sys_more_enabled = false;
    _sys_more_abort = false;
    _cycle_baseline_bytes = live_allocated_bytes();
}

static void check_clean_ownership(void) {
    CHECK_EQ(mock_apps_pending_keys(), 0);
    CHECK(!ui_fullscreen());
    CHECK(!_sys_more_enabled);
    CHECK(!_sys_more_abort);
    CHECK_EQ(sys_open_fd_count(), 0);
    CHECK(!pipe_input_active());
    CHECK(!pipe_capture_active());
#ifdef LIFECYCLE_ASAN
    CHECK_EQ(live_allocated_bytes(), _cycle_baseline_bytes);
#endif
}

static bool printed(const char *needle) {
    return strstr(mock_apps_output(), needle) != NULL;
}

static void test_dashboard_home_cycles(void) {
    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        mock_apps_push_key(0x1B);
        app_dashboard(NULL);
        check_clean_ownership();
    }

    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        mock_apps_push_key('g');
        mock_apps_push_key(0x1B);
        mock_apps_push_key(0x1B);
        app_dashboard(NULL);
        check_clean_ownership();
    }

    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        mock_apps_push_key('d');
        mock_apps_push_key('q');
        mock_apps_push_key(0x1B);
        app_dashboard(NULL);
        check_clean_ownership();
        CHECK_STR_EQ(mock_apps_last_command(), "todo");
    }

    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        mock_apps_push_key(0x1B);
        app_home(NULL);
        check_clean_ownership();
    }
}

static void test_timed_app_cycles(void) {
    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        mock_apps_push_key('q');
        app_clock(NULL);
        check_clean_ownership();
    }

    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        mock_apps_push_key('q');
        app_sysmon(NULL);
        check_clean_ownership();
    }

    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        mock_apps_push_key('q');
        app_stopwatch(NULL);
        check_clean_ownership();
    }

    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        mock_apps_push_key('q');
        app_pomodoro("1 1");
        check_clean_ownership();
    }

    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        app_cal("12 2026");
        CHECK(printed("December 2026"));
        check_clean_ownership();
    }
}

static void test_paint_and_sprite_cycles(void) {
    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        lcd_cursor_enable(true, true);
        mock_apps_push_key('q');
        app_paint(NULL);
        check_clean_ownership();
        CHECK(mock_lcd_cursor_enabled());
        CHECK(mock_lcd_cursor_block());
    }

    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        lcd_cursor_enable(true, false);
        mock_apps_push_key('q');
        app_sprite(NULL);
        check_clean_ownership();
        CHECK(mock_lcd_cursor_enabled());
        CHECK(!mock_lcd_cursor_block());
    }

    /* Standalone Esc exits without blocking for or consuming the next key. */
    reset_env();
    lcd_cursor_enable(true, true);
    mock_apps_push_key(27);
    mock_apps_push_key('z');
    app_paint(NULL);
    CHECK_EQ(mock_apps_pending_keys(), 1);
    CHECK(mock_lcd_cursor_enabled());
    CHECK(mock_lcd_cursor_block());
    CHECK(!ui_fullscreen());

    reset_env();
    lcd_cursor_enable(true, false);
    mock_apps_push_key(27);
    mock_apps_push_key('z');
    app_sprite(NULL);
    CHECK_EQ(mock_apps_pending_keys(), 1);
    CHECK(mock_lcd_cursor_enabled());
    CHECK(!mock_lcd_cursor_block());
    CHECK(!ui_fullscreen());
}

static void test_terminal_editor_and_languages(void) {
    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        mock_apps_push_key('a');
        mock_apps_push_key('b');
        mock_apps_push_key(0x18);
        app_terminal(NULL);
        check_clean_ownership();
        CHECK(printed("Raw terminal mode"));
        CHECK(strstr(mock_apps_output(), "ab") != NULL);
    }

    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        mock_apps_push_line("quit!");
        app_edit("/LIFECYCLE.TC");
        CHECK(printed("Satchel/OS line editor"));
        check_clean_ownership();
    }

    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        app_pilot("-demo");
        CHECK(printed("HELLO FROM HB PILOT"));
        check_clean_ownership();
    }

    for (int i = 0; i < LIFECYCLE_CYCLES; i++) {
        reset_env();
        mock_apps_push_key('q');
        app_games(NULL);
        check_clean_ownership();
    }
}

static void test_open_handle_accounting(void) {
    reset_env();
    const uint8_t byte = 'x';
    CHECK_EQ(fat_create("/FD.TXT", &byte, 1), FAT_OK);
    CHECK_EQ(sys_open_fd_count(), 0);

    int fd1 = sys_open("/FD.TXT", O_RDONLY);
    CHECK(fd1 >= 0);
    int fd2 = sys_open("/FD.TXT", O_RDONLY);
    CHECK(fd2 >= 0);
    CHECK(fd1 != fd2);
    CHECK_EQ(sys_open_fd_count(), 2);

    CHECK_EQ(sys_close(fd1), 0);
    CHECK_EQ(sys_open_fd_count(), 1);
    CHECK_EQ(sys_close(fd2), 0);
    CHECK_EQ(sys_open_fd_count(), 0);
    CHECK_EQ(sys_close(fd2), 0);

    check_clean_ownership();
}

void test_app_lifecycle(void) {
    test_dashboard_home_cycles();
    test_timed_app_cycles();
    test_paint_and_sprite_cycles();
    test_terminal_editor_and_languages();
    test_open_handle_accounting();
}
