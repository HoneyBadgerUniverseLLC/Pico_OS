/*
 * mock_apps.c — host-test doubles for the application layer.
 */
#include "mock_apps.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "apps/app_internal.h"
#include "core/path_util.h"
#include "kbd.h"
#include "mapp.h"
#include "pipe.h"
#include "syscall.h"
#include "ui/ui.h"

uint8_t g_app_io_buf[APP_READ_MAX + 1];
char _sys_cwd[256] = "/";
int64_t _sys_epoch_offset_ms = 1;

static char _output[16384];
static size_t _output_len;
static char _line[256];
static char _last_line[256];
static char _last_command[32];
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
static bool _esc;
static bool _csi;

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
    _line[0] = '\0';
}

static app_settings_state_t settings;
static char edited_path[256];

void mock_apps_edit_text(bool enabled) {
    settings.edit_text = enabled;
}

const char *mock_apps_edited_path(void) {
    return edited_path;
}

void mock_apps_reset(void) {
    settings = (app_settings_state_t){0};
    edited_path[0] = 0;
    documents_clear();
    _output[0] = '\0';
    _output_len = 0;
    _line[0] = '\0';
    _last_line[0] = '\0';
    _last_command[0] = '\0';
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
    _esc = false;
    _csi = false;
}

void mock_apps_push_key(int key) {
    if (_key_count < (int)(sizeof _keys / sizeof _keys[0])) _keys[_key_count++] = key;
}

void mock_apps_push_line(const char *line) {
    if (_line_count >= (int)(sizeof _lines / sizeof _lines[0])) return;
    snprintf(_lines[_line_count++], sizeof _lines[0], "%s", line ? line : "");
}

int mock_apps_pending_keys(void) {
    return (int)(_key_count - _key_pos);
}

int kbd_getc(void) {
    if (_key_pos < _key_count) return _keys[_key_pos++];
    /* Never let a missing scripted key hang the host tests. Interpreter runs
       poll this for every statement, so the guard must be generous enough to
       finish a bundled program while still bounding a stuck loop. */
    if (++_empty_polls > 100000) {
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
        if (_line[0]) snprintf(_last_line, sizeof _last_line, "%s", _line);
        _line[0] = '\0';
        return;
    }
    size_t len = strlen(_line);
    if (len + 1 < sizeof _line) {
        _line[len] = c;
        _line[len + 1] = '\0';
    }

    /* Mirror the console into the virtual LCD, suppressing ANSI sequences
       the way syscall.c does on hardware. */
    if (_esc) {
        _csi = c == '[';
        _esc = false;
        return;
    }
    if (_csi) {
        if ((unsigned char)c >= 0x40 && (unsigned char)c <= 0x7E) _csi = false;
        return;
    }
    if ((unsigned char)c == 0x1B) {
        _esc = true;
        return;
    }
    if (c == '\n' || c == '\r' || c == '\b' ||
        ((unsigned char)c >= 0x20 && (unsigned char)c <= 0x7E)) {
        lcd_putc(c);
    }
}

const char *mock_apps_last_line(void) {
    return _line[0] ? _line : _last_line;
}

const char *mock_apps_last_command(void) {
    return _last_command;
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
    snprintf(edited_path, sizeof edited_path, "%s", path);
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
    return &settings;
}

bool _sys_more_abort;
bool _sys_more_enabled;

void sys_show_info(void) {
    app_run("sysinfo", "");
}

void sys_more_set(bool enabled) {
    _sys_more_enabled = enabled;
    _sys_more_abort = false;
}

bool app_run(const char *cmd, const char *arg) {
    (void)arg;
    snprintf(_last_command, sizeof _last_command, "%s", cmd ? cmd : "");
    return true;
}

int kbd_battery_percent(void) {
    return 82;
}

void kbd_clear_repeat(void) {}

/* Ignore the menu selection key until release or a different key. */
void kbd_suppress_held(void) {}

bool pipe_input_active(void) {
    return false;
}

int pipe_input_read(void *dst, size_t cap) {
    (void)dst;
    (void)cap;
    return -1;
}

bool shell_run_command(const char *cmdline) {
    (void)cmdline;
    return false;
}

int load_file_bytes(const char *path, uint8_t *buf, size_t cap, uint32_t *out_len,
                    const char *label) {
    (void)label;
    if (!buf || cap == 0 || !out_len) return -1;
    char abs[APP_TOKEN_MAX];
    path_make_abs(_sys_cwd, path, abs, sizeof abs);
    fat_file_t file;
    if (fat_open(abs, &file) != FAT_OK || file.size >= cap) return -1;
    int32_t n = fat_read(&file, buf, file.size);
    if (n < 0 || (uint32_t)n != file.size) return -1;
    *out_len = (uint32_t)n;
    return 0;
}

void kbd_set_backlight(uint8_t level) {
    (void)level;
}

int write_text_file(const char *path, const char *buf, const char *label) {
    (void)path;
    (void)buf;
    (void)label;
    return -1;
}

int32_t mapp_discover(void) {
    return 0;
}

int32_t mapp_catalog_truncated(void) {
    return 0;
}

const mapp_app_t *mapp_catalog_get(uint32_t index) {
    (void)index;
    return NULL;
}

bool mapp_run(const char *name) {
    (void)name;
    return false;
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

const char *month_name_local(int month) {
    static const char *const months[] = {
        "January", "February", "March",     "April",   "May",      "June",
        "July",    "August",   "September", "October", "November", "December",
    };
    if (month < 1 || month > 12) return "Unknown";
    return months[month - 1];
}

int days_in_month_local(int month, int year) {
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 30;
    bool leap = ((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0);
    return days[month - 1] + (month == 2 && leap ? 1 : 0);
}

int day_of_week_local(int y, int m, int d) {
    if (m < 3) {
        m += 12;
        y--;
    }
    int k = y % 100;
    int j = y / 100;
    int h = (d + (13 * (m + 1)) / 5 + k + k / 4 + j / 4 + 5 * j) % 7;
    return (h + 6) % 7;
}
