#include "apps.h"
#include "console.h"
#include "apps/app_internal.h"
#include "core/text_buffer.h"
#include "core/workspace.h"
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
    size_t top, left;
    bool tracking, owns, pending, exists, position_saved;
    size_t saved_pos;
    bool numbers, crlf;
    unsigned char cache[LCD_ROWS][LCD_COLS];
    char bytes[];
} screen_t;

#define SESSION_PATH "/HBEDIT.SES"
static int session_enabled = -1;

/* Never claim a file which is not a complete checkpoint. */
static fat_result_t checkpoint_read(checkpoint_t **out, size_t *length, const char **why) {
    *out = NULL;
    fat_file_t f;
    fat_result_t rc = fat_open(SESSION_PATH, &f);
    if (rc != FAT_OK) {
        if (why) *why = rc == FAT_ERR_NOTFOUND ? "No saved session" :
                        rc == FAT_ERR_NOTMOUNTED ? "SD card not mounted" : fat_result_str(rc);
        return rc;
    }
    if (f.size < sizeof(checkpoint_t) || f.size > sizeof(checkpoint_t)+APP_READ_MAX) {
        if (why) *why = f.size < sizeof(checkpoint_t) ? "Session header incomplete" :
                        "Session exceeds editor capacity";
        return FAT_ERR_IO;
    }
    checkpoint_t *r = malloc(f.size);
    if (!r) {
        if (why) *why = "Not enough memory for session";
        return FAT_ERR_IO;
    }
    int32_t n = fat_read(&f, r, f.size);
    const char *error = n < 0 ? "SD read failed" :
        n != (int32_t)f.size ? "Incomplete SD read" : checkpoint_error(r, f.size, APP_READ_MAX);
    if (!error && ci_eq(r->path, SESSION_PATH)) error = "Session points to itself";
    if (error) {
        if (why) *why = error;
        free(r);
        return FAT_ERR_IO;
    }
    if (length) *length = f.size-sizeof *r;
    *out = r;
    return FAT_OK;
}

bool editor_pending(void) {
    checkpoint_t *r;
    bool pending = checkpoint_read(&r, NULL, NULL) == FAT_OK && r->dirty;
    free(r);
    return pending;
}

static bool checkpoint_write(screen_t *s, bool dirty) {
    if (!s->tracking) return true;
    if (!dirty && !s->owns && !s->exists) return true;
    if (!dirty && !s->owns && s->position_saved && s->saved_pos == s->b.pos) return true;
    checkpoint_t *old;
    fat_result_t rc = checkpoint_read(&old, NULL, NULL);
    if (rc != FAT_OK && rc != FAT_ERR_NOTFOUND) return false;
    bool blocked = old && old->dirty && (!s->owns || strcmp(old->path, s->path) != 0);
    bool remove = !blocked && !dirty && !s->exists && s->owns && old && old->dirty;
    free(old);
    if (blocked) return false;
    if (!dirty && !s->exists) {
        if (remove && fat_unlink(SESSION_PATH) != FAT_OK) return false;
        s->owns = false;
        return true;
    }
    size_t n = sizeof(checkpoint_t) + (dirty ? s->b.len : 0);
    checkpoint_t *r = calloc(1, n);
    if (!r) return false;
    memcpy(r->magic, "PICOED1", 8);
    copy_cstr(r->path, sizeof r->path, s->path);
    r->dirty = dirty;
    r->crlf = s->crlf;
    r->pos = (uint32_t)s->b.pos;
    if (dirty) memcpy(r->text, s->b.data, s->b.len);
    checkpoint_hash(r, n, r->digest);
    rc = fat_write_atomic(SESSION_PATH, (const uint8_t *)r, (uint32_t)n);
    free(r);
    if (rc == FAT_OK) {
        s->owns = dirty;
        s->position_saved = !dirty;
        s->saved_pos = s->b.pos;
    }
    return rc == FAT_OK;
}

static void screen_open(const char *path, checkpoint_t *restore, size_t length);

void app_resume(const char *arg) {
    const char *cmd = skip_ws(arg);
    if (ci_eq(cmd, "on") || ci_eq(cmd, "off")) {
        session_enabled = ci_eq(cmd, "on");
        print_line(session_enabled ? "Editor recovery on until reboot" : "Editor recovery off until reboot");
        return;
    }
    checkpoint_t *r;
    size_t length = 0;
    const char *why = NULL;
    fat_result_t rc = checkpoint_read(&r, &length, &why);
    if (rc != FAT_OK) {
        print_line(why);
        return;
    }
    if (ci_eq(cmd, "clear")) {
        print_line(fat_unlink(SESSION_PATH) == FAT_OK ? "Session cleared" : "Cannot clear session");
    } else if (ci_eq(cmd, "status")) {
        print_line(r->dirty ? "Draft available" : "Saved position");
    } else if (!*cmd) {
        screen_open(r->path, r, length);
    } else print_line("usage: resume [on|off|status|clear]");
    free(r);
}

static void row(screen_t *,int,const char *,int,int);
static int read_key(screen_t *s,bool editing) {
    bool had_notice=false;
    uint32_t since = sys_time_ms();
    for (;;) {
        watchdog_update();
#ifdef PICO_CYW43_SUPPORTED
        net_poll();
#endif
        int c = getchar_timeout_us(0);
        if (c < 0) c = kbd_getc();
        if (c < 0) c = kbd_get_repeat();
        if (c >= 0) return c;
        if(editing && console_editor_idle){
            console_editor_idle();
            const char *note=ui_notice();
            if(!*s->message && (note || had_notice))
                row(s,LCD_ROWS-2,note?note:"^K Cut  ^U Paste  ^Z Undo  ^L Numbers",-1,0);
            had_notice=note!=NULL;
        }
        if (s->tracking && s->pending && sys_time_ms()-since >= 5000u) return -2;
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
    row(s, LCD_ROWS-1, " ^S Save ^R Run ^W Find ^X/Esc Exit", -1, 0);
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
    s->exists = true;
    b->dirty = false;
    b->other_dirty = true;
    return true;
}

static void edit_loop(screen_t *s) {
    text_buffer_t *b = &s->b;
    bool confirm = false, searching = false;
    for (;;) {
        paint(s);
        int k = read_key(s,true);
        if (k == -2) {
            s->pending = false;
            bool saved = checkpoint_write(s, b->dirty);
            if (!confirm && !searching)
                copy_cstr(s->message, sizeof s->message, saved ? "Session checkpoint saved" : "No checkpoint - check SD or resume");
            continue;
        }
        s->message[0] = 0;
        if (confirm) {
            if (k == 'y' || k == 'Y') {
                if (s->owns && !checkpoint_write(s, false)) {
                    copy_cstr(s->message, sizeof s->message, "Cannot clear draft. Check card.");
                    confirm = false;
                    continue;
                }
                return;
            }
            confirm = false;
            continue;
        }
        if (searching) {
            size_t n = strlen(s->find);
            if (k == 27 || k == 3) searching = false;
            else if (k == 13 || k == 10) {
                searching = false;
                if (!text_find(b, s->find)) copy_cstr(s->message, sizeof s->message, "No match");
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
        case 24: case 3: case 27:
            if (!b->dirty) {
                if ((s->exists || s->owns) && !checkpoint_write(s, false)) ui_notify("Session not updated");
                return;
            }
            confirm = true;
            copy_cstr(s->message, sizeof s->message, "Discard unsaved edits? Y / N");
            break;
        case 19:
            if (save_screen(s)) {
                s->pending = false;
                copy_cstr(s->message, sizeof s->message, checkpoint_write(s, false) ? "Saved" : "Saved - session unchanged");
            } else copy_cstr(s->message, sizeof s->message, "Save failed - check size or card");
            break;
        case 23: searching = true; s->find[0] = 0; copy_cstr(s->message, sizeof s->message, "Find: _"); break;
        case 7: if (!text_find(b, s->find)) copy_cstr(s->message, sizeof s->message, "No match"); break;
        case 12: s->numbers = !s->numbers; memset(s->cache, 0, sizeof s->cache); break;
        case 15: b->overwrite = !b->overwrite; break;
        case 18: {
            if (b->len == 0) {
                copy_cstr(s->message, sizeof s->message, "Nothing to run");
                break;
            }
            /* The editor buffer never exceeds APP_READ_MAX, so this copy into
               the shared APP_READ_MAX+1 arena always terminates. */
            memcpy(g_app_io_buf, b->data, b->len);
            g_app_io_buf[b->len] = 0;
            ui_clear();
            print_line(s->path);
            const char *ext=strrchr(s->path,'.');
            char *source=(char *)g_app_io_buf;
            if(ext && ci_eq(ext,".bas"))app_basic_source(source);
            else if(ext && (ci_eq(ext,".fth") || ci_eq(ext,".forth")))app_forth_source(source);
            else if(ext && (ci_eq(ext,".pil") || ci_eq(ext,".pilot")))app_pilot_source(source);
            else app_tinyc_source(source);
            print_line("");
            print_line("any key returns to the editor");
            (void)read_key(s,false);
            memset(s->cache, 0, sizeof s->cache);
            break;
        }
        case 26: text_reverse(b); break;
        case 1: b->pos = text_start(b, p); break;
        case 5: b->pos = text_end(b, p); break;
        case 0xb5: case 16: text_vertical(b, -1); break;
        case 0xb4: case 14: text_vertical(b, 1); break;
        case 0xb6: case 2: if (p) --b->pos; break;
        case 0xb7: case 6: if (p < b->len) ++b->pos; break;
        case 8: case 127: if (p) ok = text_change(b, p-1, 1, NULL, 0); break;
        case 4: if (p < b->len) ok = text_change(b, p, 1, NULL, 0); break;
        case 25: case 11: {
            size_t start = text_start(b, p), end = text_end(b, p);
            if (end < b->len) ++end;
            if (end-start > sizeof system_clip.data-1) copy_cstr(s->message, sizeof s->message, "Line too long to cut");
            else if (end > start) {
                (void)clip_store(&system_clip, b->data+start, end-start);
                if (k == 11) ok = text_change(b, start, system_clip.len, NULL, 0);
                else copy_cstr(s->message, sizeof s->message, "Line copied");
            }
            break;
        }
        case 22: case 21: if (system_clip.len) ok = text_change(b, p, 0, system_clip.data, system_clip.len); break;
        case 13: case 10: ok = text_change(b, p, 0, "\n", 1); break;
        default:
            if ((k >= 32 && k <= 126) || k == 9) {
                char c = (char)k;
                ok = text_change(b, p, b->overwrite && p < b->len && b->data[p] != '\n', &c, 1);
            }
        }
        if (b->dirty || s->owns) s->pending = true;
        if (!ok) copy_cstr(s->message, sizeof s->message, "Buffer full - edit refused");
    }
}

void app_screen_edit(const char *path) {
    screen_open(path, NULL, 0);
}

static void screen_open(const char *path, checkpoint_t *restore, size_t length) {
    if (!path || !*path || strlen(path)+1 >= 256 ||
        (*path != '/' && strlen(sys_getcwd())+strlen(path)+2 > 256)) {
        ui_error("edit", "missing or long path");
        return;
    }
    screen_t *s = calloc(1, sizeof *s + 2*(APP_READ_MAX+1));
    if (!s) { ui_error("edit", "out of memory"); return; }
    app_make_abs(path, s->path, sizeof s->path);
    if (ci_eq(s->path, SESSION_PATH)) goto fail;
    s->tracking = session_enabled < 0 ? app_settings_get()->recovery : session_enabled != 0;
    text_buffer_t *b = &s->b;
    b->cap = APP_READ_MAX;
    b->data = s->bytes;
    b->other = s->bytes+APP_READ_MAX+1;
    s->numbers = app_settings_get()->editor_numbers;
    fat_file_t file;
    fat_result_t rc = fat_open(s->path, &file);
    s->exists = rc == FAT_OK;
    if (restore && restore->dirty) {
        memcpy(b->data, restore->text, length);
        b->len = length;
        b->dirty = true;
        s->crlf = restore->crlf;
        s->owns = s->tracking = true;
        copy_cstr(s->message, sizeof s->message, "Recovered draft - Ctrl+S replaces file");
    } else if (rc == FAT_OK) {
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
    } else if (restore || rc != FAT_ERR_NOTFOUND) goto fail;
    if (restore) b->pos = restore->pos <= b->len ? restore->pos : b->len;
    if (s->tracking && !restore && editor_pending()) {
        s->tracking = false;
        copy_cstr(s->message, sizeof s->message, "Draft pending - use resume after exit");
    }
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
