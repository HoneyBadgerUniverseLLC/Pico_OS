/*
 * test_app_system.c — dashboard, clock and timer screens on the virtual LCD.
 */
#include "apps/app_internal.h"
#include "fat.h"
#include "core/datetime.h"
#include "lcd.h"
#include "mock_apps.h"
#include "mock_lcd.h"
#include "test_sd.h"
#include "syscall.h"
#include "test_util.h"

#include <string.h>

static void reset_app(void) {
    test_sd_format();
    CHECK_EQ(fat_mount(), FAT_OK);
    mock_apps_reset();
    mock_lcd_reset();
    mock_lcd_capture_on_clear(true);
}

void test_app_system(void) {
    reset_app();
    mock_apps_push_key('b');
    mock_apps_push_key('\t');
    mock_apps_push_key('\r');
    mock_apps_push_key(27);
    app_dashboard("burrows");
    CHECK_STR_EQ(mock_apps_last_command(), "browse");
    CHECK(strstr(mock_lcd_captured_row(0), "Burrows Micro") != NULL);
    CHECK(strstr(mock_lcd_captured_row(1), "82%") != NULL);
    CHECK(strstr(mock_lcd_captured_row(4), ">[B]") != NULL);
    /* Status is below the header; a letter shortcut dispatches its app. */
    reset_app();
    mock_apps_push_key('b');
    mock_apps_push_key(0x1B);
    app_dashboard(NULL);
    CHECK_STR_EQ(mock_apps_last_command(), "browse");
    CHECK(strstr(mock_lcd_captured_row(1), "82%") != NULL);
    CHECK(strstr(mock_lcd_captured_row(1), "00:00:00") != NULL);

    CHECK(strstr(mock_lcd_captured_row(0), "Dashboard") != NULL);
    CHECK(strstr(mock_lcd_captured_row(4), "[B] Browse files") != NULL);
    CHECK(strstr(mock_lcd_captured_row(4), "[G] Games") != NULL);
    CHECK(strstr(mock_lcd_captured_row(16), "[H] Home launcher") != NULL);

    reset_app();
    mock_apps_push_key(0xB7);
    mock_apps_push_key(0xB4);
    mock_apps_push_key('\r');
    mock_apps_push_key(0x1B);
    app_dashboard(NULL);
    CHECK_STR_EQ(mock_apps_last_command(), "sprite");
    CHECK(strstr(mock_lcd_captured_row(6), ">[Y] Sprite editor") != NULL);

    /* Games owns the screen until Esc, then the dashboard restores both columns. */
    reset_app();
    mock_apps_push_key('g');
    mock_apps_push_key(0xB4);
    mock_apps_push_key('\r');
    mock_apps_push_key(' ');
    mock_apps_push_key(0x1B);
    mock_apps_push_key(0x1B);
    app_dashboard(NULL);
    CHECK_STR_EQ(mock_apps_last_command(), "coin");
    CHECK(strstr(mock_lcd_captured_row(4), "[B] Browse files") != NULL);
    CHECK(strstr(mock_lcd_captured_row(4), ">[G] Games") != NULL);
    CHECK(strstr(mock_lcd_captured_row(2), "Dice") == NULL);

    /* Ctrl-X backs out one level at a time. Trailing B must stay unread. */
    reset_app();
    mock_apps_push_key('g');
    mock_apps_push_key(0x18);
    mock_apps_push_key(0x18);
    mock_apps_push_key('b');
    mock_apps_push_key(0x1B);
    app_dashboard(NULL);
    CHECK_STR_EQ(mock_apps_last_command(), "");
    CHECK(strstr(mock_lcd_captured_row(4), ">[G] Games") != NULL);
    CHECK(strstr(mock_lcd_captured_row(LCD_ROWS - 1), "Ctrl-X") != NULL);

    /* Arrow keys navigate the same list and Enter dispatches the selection. */
    reset_app();
    mock_apps_push_key(0x0E);
    mock_apps_push_key('\r');
    mock_apps_push_key(0x1B);
    app_dashboard(NULL);
    CHECK_STR_EQ(mock_apps_last_command(), "notes");

    /* B must not launch Browse while a dashboard report is on screen. */
    const char *const reports[] = {"todo", "planner", "journal", "habits", "bookmarks", "samples"};
    for (int i = 0; i < 6; i++) {
        reset_app();
        mock_apps_push_key("dpjums"[i]);
        mock_apps_push_key('b');
        mock_apps_push_key(0x1B);
        mock_apps_push_key('q');
        app_dashboard(NULL);
        CHECK_STR_EQ(mock_apps_last_command(), reports[i]);
        CHECK(!_sys_more_enabled);
    }

    /* Search Home, open a report, dismiss it, then leave the launcher. */
    const char *queries[] = {"system info", "settings", "hardware", "packages", "todo"};
    const char *commands[] = {"sysinfo", "settings", "hw", "mpkg", "todo"};
    for (int i = 0; i < 5; i++) {
        reset_app();
        for (const char *q = queries[i]; *q; ++q)
            mock_apps_push_key(*q);
        mock_apps_push_key('\r');
        mock_apps_push_key('q');
        mock_apps_push_key(27);
        app_home(NULL);
        CHECK_EQ(mock_apps_pending_keys(), 0);
        CHECK_STR_EQ(mock_apps_last_command(), commands[i]);
        CHECK(!_sys_more_enabled);
    }

    /* Stopwatch keeps its header, live time and lap list on screen. */
    reset_app();
    mock_apps_push_key('l');
    mock_apps_push_key('q');
    app_stopwatch(NULL);
    CHECK(strstr(mock_lcd_captured_row(0), "Stopwatch") != NULL);
    CHECK(strstr(mock_lcd_captured_row(2), "00:00.000") != NULL);
    CHECK(strstr(mock_lcd_captured_row(4), "lap  1") != NULL);
    CHECK(strstr(mock_lcd_captured_row(LCD_ROWS - 1), "L lap") != NULL);

    /* The clock follows the software RTC, including the displayed day boundary. */
    int64_t saved_offset = _sys_epoch_offset_ms;
    reset_app();
    sys_set_epoch_ms(datetime_ymd_to_epoch_ms(2026, 12, 13, 0, 10, 0));
    mock_apps_push_key(0xB6);
    mock_apps_push_key('q');
    app_clock(NULL);
    CHECK(strstr(mock_lcd_captured_row(3), "Saturday, December 12, 2026") != NULL);
    CHECK(strstr(mock_lcd_captured_row(14), "-01:00") != NULL);
    CHECK(sys_now_epoch_ms() == datetime_ymd_to_epoch_ms(2026, 12, 13, 0, 10, 0));
    reset_app();
    mock_apps_push_key(0xB7);
    mock_apps_push_key('q');
    app_clock(NULL);
    CHECK(strstr(mock_lcd_captured_row(3), "Sunday, December 13, 2026") != NULL);
    CHECK(strstr(mock_lcd_captured_row(LCD_ROWS - 1), "C Calendar") != NULL);
    reset_app();
    _sys_epoch_offset_ms = 0;
    mock_apps_push_key(27);
    app_clock(NULL);
    CHECK(strstr(mock_lcd_captured_row(6), "Clock is unset") != NULL);
    _sys_epoch_offset_ms = saved_offset;

    /* Pomodoro shows the phase, countdown and quit affordance. */
    reset_app();
    mock_apps_push_key('q');
    app_pomodoro("1 1");
    CHECK(strstr(mock_lcd_captured_row(0), "Pomodoro #1  WORK") != NULL);
    CHECK(strstr(mock_lcd_captured_row(3), "01:00 remaining") != NULL);
    CHECK(strstr(mock_lcd_captured_row(LCD_ROWS - 1), "Q Quit") != NULL);
}
