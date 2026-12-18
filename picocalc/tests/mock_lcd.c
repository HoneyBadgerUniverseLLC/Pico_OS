/*
 * mock_lcd.c — virtual text LCD for host tests.
 */
#include "mock_lcd.h"

#include <stdint.h>
#include <string.h>

#include "lcd.h"

static char _cells[LCD_ROWS][LCD_COLS];
static char _snapshot[LCD_ROWS][LCD_COLS];
static bool _capture_on_clear;
static uint32_t _fg = LCD_WHITE;
static uint32_t _bg = LCD_BLACK;
static int _cur_col;
static int _cur_row;
static bool _cursor_enabled;
static bool _cursor_block;

void mock_lcd_reset(void) {
    memset(_cells, ' ', sizeof _cells);
    memset(_snapshot, ' ', sizeof _snapshot);
    _capture_on_clear = false;
    _fg = LCD_WHITE;
    _bg = LCD_BLACK;
    _cur_col = 0;
    _cur_row = 0;
    _cursor_enabled = false;
    _cursor_block = false;
}

static void copy_row(char *buf, const char *cells, int row) {
    if (row < 0 || row >= LCD_ROWS) {
        buf[0] = '\0';
        return;
    }
    memcpy(buf, cells + (size_t)row * LCD_COLS, LCD_COLS);
    buf[LCD_COLS] = '\0';
    size_t len = LCD_COLS;
    while (len > 0 && buf[len - 1] == ' ')
        buf[--len] = '\0';
}

const char *mock_lcd_row(int row) {
    static char buf[LCD_COLS + 1];
    copy_row(buf, &_cells[0][0], row);
    return buf;
}

const char *mock_lcd_captured_row(int row) {
    static char buf[LCD_COLS + 1];
    copy_row(buf, &_snapshot[0][0], row);
    return buf;
}

void mock_lcd_capture_on_clear(bool on) {
    _capture_on_clear = on;
}

void lcd_cls(uint32_t bg) {
    (void)bg;
    if (_capture_on_clear) memcpy(_snapshot, _cells, sizeof _cells);
    memset(_cells, ' ', sizeof _cells);
    _cur_col = 0;
    _cur_row = 0;
}

void lcd_set_fg(uint32_t color) {
    _fg = color;
}
void lcd_set_bg(uint32_t color) {
    _bg = color;
}
uint32_t lcd_get_fg(void) {
    return _fg;
}
uint32_t lcd_get_bg(void) {
    return _bg;
}

void lcd_set_cursor(int col, int row) {
    _cur_col = col;
    _cur_row = row;
}

void lcd_draw_cell(int col, int row, char c, uint32_t fg, uint32_t bg) {
    (void)fg;
    (void)bg;
    if (col < 0 || col >= LCD_COLS || row < 0 || row >= LCD_ROWS) return;
    _cells[row][col] = c;
}

void lcd_draw_str(uint16_t x, uint16_t y, const char *s, uint32_t fg, uint32_t bg) {
    (void)fg;
    (void)bg;
    int col = (int)(x / LCD_CHAR_W);
    int row = (int)(y / LCD_CHAR_H);
    for (; *s; s++, col++) {
        if (col >= LCD_COLS) break;
        if (row >= 0 && row < LCD_ROWS) _cells[row][col] = *s;
    }
}

static void _scroll(void) {
    memmove(_cells[0], _cells[1], (LCD_ROWS - 1) * LCD_COLS);
    memset(_cells[LCD_ROWS - 1], ' ', LCD_COLS);
    _cur_row = LCD_ROWS - 1;
}

void lcd_putc(char c) {
    if (_cur_row < 0) _cur_row = 0;
    if (_cur_row >= LCD_ROWS) _cur_row = LCD_ROWS - 1;
    if (c == '\n') {
        _cur_col = 0;
        if (++_cur_row >= LCD_ROWS) _scroll();
        return;
    }
    if (c == '\r') {
        _cur_col = 0;
        return;
    }
    if (c == '\b') {
        if (_cur_col > 0) {
            _cur_col--;
            _cells[_cur_row][_cur_col] = ' ';
        }
        return;
    }
    if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7E) c = '?';
    _cells[_cur_row][_cur_col] = c;
    if (++_cur_col >= LCD_COLS) {
        _cur_col = 0;
        if (++_cur_row >= LCD_ROWS) _scroll();
    }
}

void lcd_lock(void) {}
void lcd_unlock(void) {}

void lcd_draw_pixel(uint16_t x, uint16_t y, uint32_t color) {
    (void)x;
    (void)y;
    (void)color;
}

void lcd_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint32_t color) {
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    (void)color;
}

void lcd_draw_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint32_t color) {
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    (void)color;
}

void lcd_draw_hline(uint16_t x, uint16_t y, uint16_t w, uint32_t color) {
    (void)x;
    (void)y;
    (void)w;
    (void)color;
}

void lcd_draw_vline(uint16_t x, uint16_t y, uint16_t h, uint32_t color) {
    (void)x;
    (void)y;
    (void)h;
    (void)color;
}

void lcd_blit_row(uint16_t x, uint16_t y, uint16_t w, const uint8_t *rgb888) {
    (void)x;
    (void)y;
    (void)w;
    (void)rgb888;
}

void lcd_cursor_enable(bool enable, bool block) {
    _cursor_enabled = enable;
    _cursor_block = block;
}

bool lcd_cursor_enabled(void) {
    return _cursor_enabled;
}
bool lcd_cursor_is_block(void) {
    return _cursor_block;
}

bool mock_lcd_cursor_enabled(void) {
    return _cursor_enabled;
}
bool mock_lcd_cursor_block(void) {
    return _cursor_block;
}
