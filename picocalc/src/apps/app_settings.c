/*
 * apps/app_settings.c — Persistent settings and themes.
 */
#include "apps.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/app_internal.h"
#include "core/onboarding.h"
#include "core/theme_file.h"
#include "kbd.h"
#include "lcd.h"
#include "syscall.h"
#include "ui/ui.h"

#define SETTINGS_FILE    "/SETTINGS.CFG"
static app_settings_state_t g_settings;
static bool settings_read_failed;

static void settings_reset_defaults(void) {
    memset(&g_settings, 0, sizeof g_settings);
    g_settings.backlight = 128;
    g_settings.editor_numbers = true;
    g_settings.browser_preview = true;
    g_settings.track_recent = true;
    documents_clear();
    copy_cstr(g_settings.device_name, sizeof g_settings.device_name, "PicoCalc");
    copy_cstr(g_settings.notes_path, sizeof g_settings.notes_path, "/NOTES.TXT");
    copy_cstr(g_settings.home_path, sizeof g_settings.home_path, "/");
    copy_cstr(g_settings.theme, sizeof g_settings.theme, "noir");
}

static void settings_set_path(char *dst, size_t dst_sz, const char *value, const char *fallback) {
    const char *v = skip_ws(value);
    if (!*v || ci_eq(v, "default")) {
        copy_cstr(dst, dst_sz, fallback ? fallback : "");
    } else if (ci_eq(v, "none") || ci_eq(v, "off")) {
        dst[0] = '\0';
    } else {
        app_make_abs(v, dst, dst_sz);
    }
}

static void settings_apply_pair(const char *key, const char *value) {
    const char *v = skip_ws(value ? value : "");
    if (!key || !*key) return;

    if (ci_eq(key, "recovery")) {
        g_settings.recovery = ci_eq(v, "on");
    } else if (ci_eq(key, "recent")) {
        if (ci_eq(v, "on") || ci_eq(v, "off")) g_settings.track_recent = ci_eq(v, "on");
    } else if (ci_eq(key, "text")) {
        if (ci_eq(v, "edit") || ci_eq(v, "read")) g_settings.edit_text = ci_eq(v, "edit");
    } else if (ci_eq(key, "preview")) {
        if (ci_eq(v, "on") || ci_eq(v, "off")) g_settings.browser_preview = ci_eq(v, "on");
    } else if (ci_eq(key, "numbers")) {
        if (ci_eq(v, "on") || ci_eq(v, "off")) g_settings.editor_numbers = ci_eq(v, "on");
    } else if (ci_eq(key, "backlight")) {
        /* A damaged preference must not turn off the display on boot. */
        if (!*v) return;
        int level = 0;
        for (const char *p = v; *p; ++p) {
            if (*p < '0' || *p > '9') return;
            level = level * 10 + (*p - '0');
            if (level > 255) return;
        }
        g_settings.backlight = level;
    } else if (ci_eq(key, "notes")) {
        settings_set_path(g_settings.notes_path, sizeof g_settings.notes_path, v, "/NOTES.TXT");
    } else if (ci_eq(key, "home")) {
        char tmp[APP_TOKEN_MAX];
        settings_set_path(tmp, sizeof tmp, v, "/");
        if (fat_is_dir(tmp) == FAT_OK) copy_cstr(g_settings.home_path, sizeof g_settings.home_path, tmp);
        else print_line("settings: home must be an existing directory");
    } else if (ci_eq(key, "startup")) {
        if (!*v || ci_eq(v, "none") || ci_eq(v, "shell")) {
            g_settings.startup_app[0] = '\0';
        } else {
            char token[APP_TOKEN_MAX];
            next_token(v, token, sizeof token);
            copy_cstr(g_settings.startup_app, sizeof g_settings.startup_app, token);
        }
    } else if (ci_eq(key, "autorun")) {
        settings_set_path(g_settings.autorun_path, sizeof g_settings.autorun_path, v, "");
    } else if (ci_eq(key, "theme")) {
        copy_cstr(g_settings.theme, sizeof g_settings.theme, v);
    } else if (ci_eq(key, "name")) {
        /* Only accept a name the wizard would also accept, so a hand-edited
           file cannot inject control characters into the dashboard. */
        if (onboarding_name_valid(v))
            copy_cstr(g_settings.device_name, sizeof g_settings.device_name, v);
        else
            print_line("settings: name must be 1-23 letters, digits, spaces, - _ or '");
    }
}

/* Themes are owned by the UI layer; settings only persists the name. */
static bool theme_apply_by_name(const char *name) {
    if (ui_theme_set(name)) return true;
    return ui_theme_set_index(0); /* fall back to the default palette */
}

static void settings_apply_live(void) {
    if (g_settings.backlight < 0) g_settings.backlight = 0;
    if (g_settings.backlight > 255) g_settings.backlight = 255;
    kbd_set_backlight((uint8_t)g_settings.backlight);
    if (*g_settings.home_path) (void)sys_chdir(g_settings.home_path);
    (void)theme_apply_by_name(*g_settings.theme ? g_settings.theme : "noir");
}

static bool settings_load(bool verbose) {
    char *buf = (char *)g_app_io_buf;
    fat_file_t file;
    fat_result_t rc = fat_open(SETTINGS_FILE, &file);
    settings_read_failed = rc != FAT_ERR_NOTFOUND;
    if (rc == FAT_ERR_NOTFOUND) {
        if (verbose) print_line("settings: no saved preferences");
        return false;
    }
    if (rc != FAT_OK || file.size >= APP_READ_MAX ||
        (file.size && fat_read(&file, buf, file.size) != (int32_t)file.size) ||
        memchr(buf, 0, file.size)) {
        if (verbose) print_line("settings: read failed or invalid file");
        return false;
    }
    settings_read_failed = false;
    int n = (int)file.size;
    settings_reset_defaults();
    buf[n] = '\0';

    char *saveptr = NULL;
    for (char *line = strtok_r(buf, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
        rtrim_in_place(line);
        char *s = (char *)skip_ws(line);
        if (!*s || *s == '#') continue;
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq++ = '\0';
        rtrim_in_place(s);
        settings_apply_pair(s, eq);
    }

    g_settings.loaded = true;
    settings_apply_live();
    if (verbose) print_line("settings: loaded");
    return true;
}

#ifndef SATCHEL_PROFILE_FIXTURE
static bool settings_write(const app_settings_state_t *st, bool verbose) {
    char *buf = (char *)g_app_io_buf;
    if (settings_read_failed) {
        if (verbose) print_line("settings: reload with settings load before saving");
        return false;
    }
    int n = snprintf(buf, APP_READ_MAX,
                     "# Satchel/OS settings\n"
                     "NAME=%s\n"
                     "BACKLIGHT=%d\n"
                     "HOME=%s\n"
                     "NOTES=%s\n"
                     "STARTUP=%s\n"
                     "AUTORUN=%s\n"
                     "THEME=%s\n"
                     "NUMBERS=%s\n"
                     "PREVIEW=%s\n"
                     "TEXT=%s\n"
                     "RECENT=%s\n"
                     "RECOVERY=%s\n",
                     *st->device_name ? st->device_name : "PicoCalc",
                     st->backlight,
                     *st->home_path ? st->home_path : "/",
                     *st->notes_path ? st->notes_path : "/NOTES.TXT",
                     *st->startup_app ? st->startup_app : "none",
                     *st->autorun_path ? st->autorun_path : "none",
                     *st->theme ? st->theme : "noir",
                     st->editor_numbers ? "on" : "off",
                     st->browser_preview ? "on" : "off",
                     st->edit_text ? "edit" : "read",
                     st->track_recent ? "on" : "off",
                     st->recovery ? "on" : "off");
    if (n < 0 || n >= (int)APP_READ_MAX) {
        if (verbose) print_line("settings: buffer overflow while saving");
        return false;
    }
    if (sys_fwrite(SETTINGS_FILE, buf, (uint32_t)n) < 0) {
        if (verbose) print_line("settings: save failed");
        return false;
    }
    if (verbose) ui_ok("settings saved");
    ui_notify("settings saved");
    return true;
}

static bool settings_save(bool verbose) {
    if (!settings_write(&g_settings, verbose)) return false;
    g_settings.loaded = true;
    return true;
}

void app_prefs(const char *arg) {
    (void)arg;
    app_settings_state_t *draft = malloc(sizeof *draft);
    if (!draft) { print_line("prefs: out of memory"); return; }
    *draft = g_settings;
    int sel = 0, theme = ui_theme_current();
    for (;;) {
        char labels[7][40];
        snprintf(labels[0], 40, "Theme          %.22s", draft->theme);
        snprintf(labels[1], 40, "Backlight      %d", draft->backlight);
        snprintf(labels[2], 40, "Line numbers   %s", draft->editor_numbers ? "On" : "Off");
        snprintf(labels[3], 40, "File preview   %s", draft->browser_preview ? "On" : "Off");
        snprintf(labels[4], 40, "Text files     %s", draft->edit_text ? "Editor" : "Reader");
        snprintf(labels[5], 40, "Recent files   %s", draft->track_recent ? "On" : "Off");
        snprintf(labels[6], 40, "SD draft copy  %s", draft->recovery ? "On" : "Off");
        const char *rows[] = {labels[0], labels[1], labels[2], labels[3], labels[4], labels[5], labels[6],
                              "Save and close", "Cancel"};
        sel = ui_menu("Preferences", "Enter changes value", rows, 9, sel);
        ui_clear();
        if (sel < 0 || sel == 8) break;
        if (sel == 0 && ui_theme_count() > 0) {
            theme = (theme+1) % ui_theme_count();
            copy_cstr(draft->theme, sizeof draft->theme, ui_theme_name(theme));
        } else if (sel == 1) {
            draft->backlight = draft->backlight >= 255 ? 0 :
                draft->backlight >= 224 ? 255 : draft->backlight + 32;
        } else if (sel == 2) draft->editor_numbers = !draft->editor_numbers;
        else if (sel == 3) draft->browser_preview = !draft->browser_preview;
        else if (sel == 4) draft->edit_text = !draft->edit_text;
        else if (sel == 5) draft->track_recent = !draft->track_recent;
        else if (sel == 6) draft->recovery = !draft->recovery;
        else if (sel == 7) {
            if (settings_write(draft, true)) {
                g_settings = *draft;
                g_settings.loaded = true;
                if (!g_settings.track_recent) documents_clear();
                kbd_set_backlight((uint8_t)g_settings.backlight);
                (void)theme_apply_by_name(g_settings.theme);
            }
            break;
        }
    }
    free(draft);
}

static void settings_show(void) {
    char value[96];
    ui_title("Settings");

    ui_label_value("name", *g_settings.device_name ? g_settings.device_name : "PicoCalc");
    snprintf(value, sizeof value, "%d", g_settings.backlight);
    ui_label_value("backlight", value);
    ui_label_value("recovery", g_settings.recovery ? "on" : "off");
    ui_label_value("recent", g_settings.track_recent ? "on" : "off");
    ui_label_value("text", g_settings.edit_text ? "edit" : "read");
    ui_label_value("preview", g_settings.browser_preview ? "on" : "off");
    ui_label_value("numbers", g_settings.editor_numbers ? "on" : "off");
    ui_label_value("home", *g_settings.home_path ? g_settings.home_path : "/");
    ui_label_value("notes", *g_settings.notes_path ? g_settings.notes_path : "/NOTES.TXT");
    ui_label_value("startup", *g_settings.startup_app ? g_settings.startup_app : "(none)");
    ui_label_value("autorun", *g_settings.autorun_path ? g_settings.autorun_path : "(none)");
    ui_label_value("theme", *g_settings.theme ? g_settings.theme : "noir");
    ui_line(UI_MUTED, "  settings set KEY VALUE");
}

void app_settings(const char *arg) {
    char cmd[APP_TOKEN_MAX];
    char key[APP_TOKEN_MAX];
    const char *s = next_token(arg, cmd, sizeof cmd);

    if (!*cmd || ci_eq(cmd, "show")) {
        settings_show();
        return;
    }

    if (ci_eq(cmd, "save")) {
        settings_save(true);
        return;
    }
    if (ci_eq(cmd, "load")) {
        settings_load(true);
        settings_show();
        return;
    }
    if (ci_eq(cmd, "reset")) {
        settings_reset_defaults();
        settings_apply_live();
        settings_save(true);
        settings_show();
        return;
    }

    if (ci_eq(cmd, "set")) {
        s = next_token(s, key, sizeof key);
    } else {
        copy_cstr(key, sizeof key, cmd);
    }

    s = skip_ws(s);
    if (!*key || !*s) {
        print_line("usage: settings set [backlight|home|notes|startup|autorun|theme|numbers|preview|text|recent] VALUE");
        return;
    }

    if (ci_eq(key, "text") || ci_eq(key, "recent")) {
        bool text = ci_eq(key, "text");
        if (text ? (!ci_eq(s, "edit") && !ci_eq(s, "read")) : (!ci_eq(s, "on") && !ci_eq(s, "off"))) {
            print_line(text ? "usage: settings set text edit|read" : "usage: settings set recent on|off");
            return;
        }
        bool *option = text ? &g_settings.edit_text : &g_settings.track_recent;
        bool previous = *option;
        settings_apply_pair(key, s);
        if (!settings_save(true)) *option = previous;
        else if (!g_settings.track_recent) documents_clear();
        return;
    }
    if (ci_eq(key, "numbers") || ci_eq(key, "preview")) {
        if (!ci_eq(s, "on") && !ci_eq(s, "off")) {
            print_line("usage: settings set [numbers|preview] on|off");
            return;
        }
        bool *option = ci_eq(key, "preview") ? &g_settings.browser_preview : &g_settings.editor_numbers;
        bool previous = *option;
        settings_apply_pair(key, s);
        if (!settings_save(true)) *option = previous;
        return;
    }
    settings_apply_pair(key, s);
    settings_apply_live();
    settings_save(true);
    settings_show();
}

void app_set(const char *arg) {
    app_settings(arg);
}

/* theme — switch color scheme */
void app_theme(const char *arg) {
    const char *name = skip_ws(arg);

    if (!*name) {
        ui_line(UI_ACCENT, "Themes");
        ui_rule(LCD_COLS);
        for (int i = 0; i < ui_theme_count(); i++) {
            const char *n = ui_theme_name(i);
            bool cur = (i == ui_theme_current());
            ui_printf(cur ? UI_SUCCESS : UI_TEXT, "  %c %s\n",
                      cur ? '*' : ' ', n);
        }
        ui_line(UI_MUTED, "  theme NAME to apply");
        return;
    }

    if (strcmp(name, "default") == 0) name = "noir";

    if (!ui_theme_set(name)) {
        ui_error("theme", "unknown name; run 'theme' for the list");
        return;
    }

    copy_cstr(g_settings.theme, sizeof g_settings.theme, name);
    settings_save(false);
    ui_ok(name);
}

const app_settings_state_t *app_settings_get(void) {
    return &g_settings;
}

void app_settings_init(void) {
    settings_reset_defaults();
    settings_load(false);
    settings_apply_live();
}

/* ---- User themes loaded from /themes ---------------------------------- */

static void theme_apply_file(const char *path, const char *fallback_name) {
    char text[2048];
    int n = sys_fread(path, text, sizeof text - 1);
    if (n <= 0) return;
    text[n] = '\0';

    theme_file_t parsed;
    if (!theme_file_parse(&parsed, text, (size_t)n)) return;

    uint32_t colors[UI_ROLE_COUNT];
    for (int role = 0; role < UI_ROLE_COUNT; role++) {
        if (parsed.set_mask & (1u << (unsigned)role)) {
            colors[role] = parsed.color[role];
        } else {
            uint32_t base = LCD_WHITE;
            (void)ui_theme_color(0, role, &base);
            colors[role] = base;
        }
    }
    const char *name = parsed.name[0] ? parsed.name : fallback_name;
    (void)ui_theme_register(name, colors);
}

/* The directory walk borrows the FAT driver's shared sector buffer, so the
   visitor only records names; the palettes are loaded once the enumeration
   has finished (see core/theme_file.c). */
static theme_scan_t _theme_scan;

static void theme_scan_cb(const char *short_name, const char *long_name,
                          uint32_t size, bool is_dir, void *ctx) {
    (void)size;
    (void)theme_scan_visit((theme_scan_t *)ctx, short_name, long_name, is_dir);
}

void app_settings_load_user_themes(void) {
    ui_theme_clear_user();
    if (fat_is_dir("/themes") != FAT_OK) return;

    theme_scan_reset(&_theme_scan);
    (void)fat_ls_ex("/themes", theme_scan_cb, &_theme_scan);
    for (int i = 0; i < _theme_scan.count; i++)
        theme_apply_file(_theme_scan.path[i], _theme_scan.name[i]);
}

void app_settings_reload_theme(void) {
    (void)theme_apply_by_name(*g_settings.theme ? g_settings.theme : "noir");
}

bool app_settings_is_fresh(void) {
    /* Probe with fat_open rather than a zero-length read: a successful read
       of nothing returns 0, which is indistinguishable from an empty file. */
    fat_file_t file;
    return fat_open(SETTINGS_FILE, &file) == FAT_ERR_NOTFOUND;
}

bool app_settings_apply_onboarding(const char *name, const char *theme, int backlight) {
    if (name && onboarding_name_valid(name))
        copy_cstr(g_settings.device_name, sizeof g_settings.device_name, name);
    if (theme && *theme) copy_cstr(g_settings.theme, sizeof g_settings.theme, theme);
    if (backlight < 0) backlight = 0;
    if (backlight > 255) backlight = 255;
    g_settings.backlight = backlight;

    settings_apply_live();
    /* Persist, then re-read so the file on the card and the live state can
       never disagree. */
    if (!settings_save(false)) return false;
    (void)settings_load(false);
    return true;
}

#endif /* SATCHEL_PROFILE_FIXTURE */
