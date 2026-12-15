#pragma once
#include <stdbool.h>

/*
 * mock_lcd.h — virtual text LCD for host tests.
 *
 * The real ui/ layer draws headers, footers and menus with lcd_draw_cell()
 * and lcd_draw_str(). This mock records those cells so tests can assert what
 * a screen would show without hardware.
 */
void mock_lcd_reset(void);

/* One drawn row with trailing spaces trimmed, or "" for a bad row. */
const char *mock_lcd_row(int row);

/* Keep the cells from just before the next clear, so a screen that cleans up
   on exit can still be asserted. */
void mock_lcd_capture_on_clear(bool on);
const char *mock_lcd_captured_row(int row);

/* Cursor state recorded from lcd_cursor_enable() for ownership checks. */
bool mock_lcd_cursor_enabled(void);
bool mock_lcd_cursor_block(void);
