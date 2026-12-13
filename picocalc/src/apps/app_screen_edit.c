#include "apps.h"
#include "apps/app_internal.h"
#include "core/text_buffer.h"
#include "syscall.h"
#include "ui/ui.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef PICO_CYW43_SUPPORTED
#include "net.h"
#endif

#define BODY (LCD_ROWS-3)
typedef struct {
    text_buffer_t b;
    char path[256], find[32], message[64];
    size_t top, left, clip_len;
    char clip[256];
    bool numbers, crlf;
    unsigned char cache[LCD_ROWS][LCD_COLS];
    char bytes[];
} screen_t;

static int read_key(void) {
    for (;;) {
        watchdog_update();
#ifdef PICO_CYW43_SUPPORTED
        net_poll();
#endif
        int c = getchar_timeout_us(0);
        if (c < 0) c = kbd_getc();
        if (c < 0) c = kbd_get_repeat();
        if (c >= 0) return c;
        sleep_ms(2);
    }
}

static void row(screen_t *s, int y, const char *str, int cursor, int margin) {
    size_t len = strlen(str);
    for (int x = 0; x < LCD_COLS; x++) {
        unsigned char c = (size_t)x < len ? (unsigned char)str[x] : ' ';
        if (c < 32 || c > 126) c = ' ';
        bool mark = x == cursor;
        unsigned char code = c | (mark ? 128 : 0);
        if (s->cache[y][x] == code) continue;
        s->cache[y][x] = code;
        bool bar = y == 0 || y == LCD_ROWS-1;
        uint32_t fg = ui_color(bar ? UI_SELECT_TEXT : x < margin ? UI_MUTED : UI_TEXT);
        uint32_t bg = ui_color(bar ? UI_SELECT_BG : UI_BG);
        lcd_draw_cell(x, y, (char)c, mark ? bg : fg, mark ? fg : bg);
    }
}

static void paint(screen_t *s) {
    text_buffer_t *b = &s->b;
    size_t line = 0, col = b->pos-text_start(b, b->pos);
    for (size_t i = 0; i < b->pos; ++i) if (b->data[i] == '\n') line++;
    int margin = s->numbers ? 5 : 0;
    size_t width = LCD_COLS-margin;
    if (line < s->top) s->top = line;
    if (line >= s->top+BODY) s->top = line-BODY+1;
    if (col < s->left) s->left = col;
    if (col >= s->left+width) s->left = col-width+1;
    char buf[96];
    snprintf(buf, sizeof buf, " %c %.21s  %s %u:%u", b->dirty ? '*' : ' ', s->path,
             b->overwrite ? "OVR" : "INS", (unsigned)line+1, (unsigned)col+1);
    row(s, 0, buf, -1, 0);
    size_t p = 0;
    for (size_t i = 0; i < s->top; ++i) p = text_end(b, p)+1;
    for (int y = 1; y <= BODY; ++y) {
        size_t n = s->top+y-1;
        buf[0] = 0;
        if (p <= b->len) {
            size_t end = text_end(b, p);
            if (margin) snprintf(buf, sizeof buf, "%4u ", (unsigned)n+1);
            size_t take = end-p > s->left ? end-p-s->left : 0;
            if (take > width) take = width;
            if (take) memcpy(buf+margin, b->data+p+s->left, take);
            buf[margin+take] = 0;
            p = end+1;
        }
        row(s, y, buf, n == line ? margin+(int)(col-s->left) : -1, margin);
    }
    row(s, LCD_ROWS-2, *s->message ? s->message : "^K Cut  ^U Paste  ^Z Undo  ^L Numbers", -1, 0);
    row(s, LCD_ROWS-1, " ^S Save  ^W Find  ^O Mode  ^X Exit", -1, 0);
}

static bool save_screen(screen_t *s) {
    text_buffer_t *b = &s->b;
    size_t n = 0;
    for (size_t i = 0; i < b->len; ++i) {
        if (s->crlf && b->data[i] == '\n') {
            if (n == b->cap) return false;
            g_app_io_buf[n++] = '\r';
        }
        if (n == b->cap) return false;
        g_app_io_buf[n++] = (uint8_t)b->data[i];
    }
    if (fat_write_atomic(s->path, g_app_io_buf, (uint32_t)n) != FAT_OK) return false;
    documents_note(s->path);
    b->dirty = false;
    b->other_dirty = true;
    return true;
}

static void edit_loop(screen_t *s) {
    text_buffer_t *b = &s->b;
    bool confirm = false, searching = false;
    for (;;) {
        paint(s);
        int k = read_key();
        s->message[0] = 0;
        if (confirm) {
            if (k == 'y' || k == 'Y') return;
            confirm = false;
            continue;
        }
        if (searching) {
            size_t n = strlen(s->find);
            if (k == 27 || k == 3) searching = false;
            else if (k == 13 || k == 10) {
                searching = false;
                if (!text_find(b, s->find)) strcpy(s->message, "No match");
            } else if ((k == 8 || k == 127) && n) s->find[n-1] = 0;
            else if (k >= 32 && k <= 126 && n+1 < sizeof s->find) {
                s->find[n] = (char)k;
                s->find[n+1] = 0;
            }
            if (searching) snprintf(s->message, sizeof s->message, "Find: %s_", s->find);
            continue;
        }
        size_t p = b->pos;
        bool ok = true;
        switch (k) {
        case 24: case 3:
            if (!b->dirty) return;
            confirm = true;
            strcpy(s->message, "Discard unsaved edits? Y / N");
            break;
        case 19:
            strcpy(s->message, save_screen(s) ? "Saved" : "Save failed - check size or card");
            break;
        case 23: searching = true; s->find[0] = 0; strcpy(s->message, "Find: _"); break;
        case 7: if (!text_find(b, s->find)) strcpy(s->message, "No match"); break;
        case 12: s->numbers = !s->numbers; memset(s->cache, 0, sizeof s->cache); break;
        case 15: b->overwrite = !b->overwrite; break;
        case 26: text_reverse(b); break;
        case 1: b->pos = text_start(b, p); break;
        case 5: b->pos = text_end(b, p); break;
        case 0xb5: case 16: text_vertical(b, -1); break;
        case 0xb4: case 14: text_vertical(b, 1); break;
        case 0xb6: case 2: if (p) --b->pos; break;
        case 0xb7: case 6: if (p < b->len) ++b->pos; break;
        case 8: case 127: if (p) ok = text_change(b, p-1, 1, NULL, 0); break;
        case 4: if (p < b->len) ok = text_change(b, p, 1, NULL, 0); break;
        case 11: {
            size_t start = text_start(b, p), end = text_end(b, p);
            if (end < b->len) ++end;
            if (end-start > sizeof s->clip) strcpy(s->message, "Line too long to cut");
            else if (end > start) {
                s->clip_len = end-start;
                memcpy(s->clip, b->data+start, s->clip_len);
                ok = text_change(b, start, s->clip_len, NULL, 0);
            }
            break;
        }
        case 21: if (s->clip_len) ok = text_change(b, p, 0, s->clip, s->clip_len); break;
        case 13: case 10: ok = text_change(b, p, 0, "\n", 1); break;
        default:
            if ((k >= 32 && k <= 126) || k == 9) {
                char c = (char)k;
                ok = text_change(b, p, b->overwrite && p < b->len && b->data[p] != '\n', &c, 1);
            }
        }
        if (!ok) strcpy(s->message, "Buffer full - edit refused");
    }
}

void app_screen_edit(const char *path) {
    if (!path || !*path || strlen(path)+1 >= 256 ||
        (*path != '/' && strlen(sys_getcwd())+strlen(path)+2 > 256)) {
        ui_error("edit", "missing or long path");
        return;
    }
    screen_t *s = calloc(1, sizeof *s + 2*(APP_READ_MAX+1));
    if (!s) { ui_error("edit", "out of memory"); return; }
    app_make_abs(path, s->path, sizeof s->path);
    text_buffer_t *b = &s->b;
    b->cap = APP_READ_MAX;
    b->data = s->bytes;
    b->other = s->bytes+APP_READ_MAX+1;
    s->numbers = app_settings_get()->editor_numbers;
    fat_file_t file;
    fat_result_t rc = fat_open(s->path, &file);
    if (rc == FAT_OK) {
        if (file.size > b->cap || (file.size && fat_read(&file, g_app_io_buf, file.size) != (int32_t)file.size))
            goto fail;
        bool lf = false;
        for (size_t i = 0; i < file.size; ++i) {
            unsigned char c = g_app_io_buf[i];
            if (c == '\r' && i+1 < file.size && g_app_io_buf[i+1] == '\n') {
                s->crlf = true;
                ++i;
                c = '\n';
            } else if (c == '\n') lf = true;
            else if ((c < 32 && c != 9) || c > 126) goto fail;
            b->data[b->len++] = (char)c;
        }
        if (lf && s->crlf) goto fail;
        documents_note(s->path);
    } else if (rc != FAT_ERR_NOTFOUND) goto fail;
    bool cursor = lcd_cursor_enabled(), block = lcd_cursor_is_block();
    lcd_cursor_enable(false, false);
    kbd_clear_repeat();
    edit_loop(s);
    kbd_clear_repeat();
    ui_clear();
    lcd_cursor_enable(cursor, block);
    free(s);
    return;
fail:
    free(s);
    ui_error("edit", "read failed, too large or unsupported text");
}
