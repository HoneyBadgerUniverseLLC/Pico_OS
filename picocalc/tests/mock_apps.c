/*
 * mock_apps.c — host-test doubles for the application layer.
 */
#include "mock_apps.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "apps/app_internal.h"
#include "core/path_util.h"
#include "kbd.h"
#include "syscall.h"
#include "ui/ui.h"

uint8_t g_app_io_buf[APP_READ_MAX + 1];
char _sys_cwd[256] = "/";
int64_t _sys_epoch_offset_ms = 1;

static char _output[16384];
static size_t _output_len;
static char _last_line[256];
static char _browsed_path[256];
static int _today_year = 2026;
static int _today_month = 12;
static int _today_day = 13;
static int _keys[16];
static int _key_count;
static int _key_pos;
static int _empty_polls;
static char _lines[16][128];
static int _line_count;
static int _line_pos;

static void capture(const char *text) {
    if (!text) return;
    size_t len = strlen(text);
    if (_output_len + len + 2 < sizeof _output) {
        memcpy(_output + _output_len, text, len);
        _output_len += len;
        _output[_output_len++] = '\n';
        _output[_output_len] = '\0';
    }
    snprintf(_last_line, sizeof _last_line, "%s", text);
}

void mock_apps_reset(void) {
    _output[0] = '\0';
    _output_len = 0;
    _last_line[0] = '\0';
    _browsed_path[0] = '\0';
    _sys_cwd[0] = '/';
    _sys_cwd[1] = '\0';
    _today_year = 2026;
    _today_month = 12;
    _today_day = 13;
    _key_count = 0;
    _key_pos = 0;
    _empty_polls = 0;
    _line_count = 0;
    _line_pos = 0;
}

void mock_apps_push_key(int key) {
    if (_key_count < (int)(sizeof _keys / sizeof _keys[0])) _keys[_key_count++] = key;
}

void mock_apps_push_line(const char *line) {
    if (_line_count >= (int)(sizeof _lines / sizeof _lines[0])) return;
    snprintf(_lines[_line_count++], sizeof _lines[0], "%s", line ? line : "");
}

int kbd_getc(void) {
    if (_key_pos < _key_count) return _keys[_key_pos++];
    /* Never let a missing scripted key hang the host tests. */
    if (++_empty_polls > 1000) {
        _empty_polls = 0;
        return 0x03;
    }
    return -1;
}

int kbd_get_repeat(void) {
    return -1;
}

const char *mock_apps_output(void) {
    return _output;
}

void mock_apps_putc(char c) {
    if (_output_len + 1 < sizeof _output) {
        _output[_output_len++] = c;
        _output[_output_len] = '\0';
    }
    if (c == '\n') {
        _last_line[0] = '\0';
        return;
    }
    size_t len = strlen(_last_line);
    if (len + 1 < sizeof _last_line) {
        _last_line[len] = c;
        _last_line[len + 1] = '\0';
    }
}

const char *mock_apps_last_line(void) {
    return _last_line;
}

int app_read_line(const char *prompt, char *buf, size_t size) {
    (void)prompt;
    if (buf && size) buf[0] = '\0';
    if (_line_pos >= _line_count) return -1;
    snprintf(buf, size, "%s", _lines[_line_pos++]);
    return (int)strlen(buf);
}

void mock_apps_set_today(int year, int month, int day) {
    _today_year = year;
    _today_month = month;
    _today_day = day;
}

void print_line(const char *s) {
    capture(s);
}

void app_draw_header(const char *title) {
    (void)title;
}

void app_screen_edit(const char *path) {
    (void)path;
}

void app_browse(const char *arg) {
    snprintf(_browsed_path, sizeof _browsed_path, "%s", arg ? arg : "");
}

bool app_dispatch_named(const char *cmd, const char *arg) {
    (void)cmd;
    (void)arg;
    return false;
}

const app_settings_state_t *app_settings_get(void) {
    static app_settings_state_t settings;
    return &settings;
}

void ui_ok(const char *msg) {
    capture(msg);
}

void ui_error(const char *what, const char *detail) {
    char line[256];
    snprintf(line, sizeof line, "%s: %s", what ? what : "error", detail ? detail : "");
    capture(line);
}

void ui_line(ui_role_t role, const char *s) {
    (void)role;
    capture(s ? s : "");
}

void ui_title(const char *title) {
    capture(title ? title : "");
}

void ui_notify(const char *msg) {
    (void)msg;
}

void ui_printf(ui_role_t role, const char *fmt, ...) {
    (void)role;
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    capture(line);
}

bool str_contains_ci(const char *hay, const char *needle) {
    if (!needle || !*needle) return true;
    for (; *hay; hay++) {
        const char *h = hay;
        const char *n = needle;
        while (*h && *n && tolower((unsigned char)*h) == tolower((unsigned char)*n)) {
            h++;
            n++;
        }
        if (!*n) return true;
    }
    return false;
}

const char *next_token(const char *s, char *tok, size_t tok_sz) {
    size_t i = 0;
    s = skip_ws(s);
    if (!s || !*s) {
        tok[0] = '\0';
        return s;
    }
    while (*s && !isspace((unsigned char)*s) && i < tok_sz - 1) {
        tok[i++] = *s++;
    }
    tok[i] = '\0';
    while (*s && !isspace((unsigned char)*s))
        s++;
    return s;
}

int str_casecmp_local(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

bool ci_eq(const char *a, const char *b) {
    return str_casecmp_local(a, b) == 0;
}

void rtrim_in_place(char *s) {
    if (!s) return;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1]))
        s[--len] = '\0';
}

void app_make_abs(const char *path, char *out, size_t out_sz) {
    path_make_abs(_sys_cwd, path, out, out_sz);
}

int build_year_local(void) {
    return _today_year;
}
int build_month_local(void) {
    return _today_month;
}
int build_day_local(void) {
    return _today_day;
}
