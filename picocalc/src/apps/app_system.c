/*
 * apps/app_system.c — Calendar, clock, dashboard, launcher, and timers.
 */
#include "apps.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/app_internal.h"
#include "core/clockface.h"
#include "core/datetime.h"
#ifdef PICO_CYW43_SUPPORTED
#include "netapps.h"
#include "net.h"
#endif
#include "core/launcher.h"
#include "kbd.h"
#include "lcd.h"
#include "mapp.h"
#include "syscall.h"
#include "ui/ui.h"

/* Non-blocking key read: serial input first, then the keypad. Legacy tools
   draw live values, so they cannot block inside sys_getchar(). */
static int system_poll_key(void) {
    int ch = getchar_timeout_us(0);
    if (ch < 0) ch = kbd_getc();
    if (ch < 0) ch = kbd_get_repeat();
    return ch;
}

/* Draw one LCD row below the header. The row is padded so a shorter value
   clears the previous one; these rows sit outside the console cursor. */
static void system_row(int row, const char *text, ui_role_t role) {
    char line[LCD_COLS + 1];
    size_t len = strlen(text);
    if (len > LCD_COLS - 2) len = LCD_COLS - 2;
    line[0] = ' ';
    memcpy(line + 1, text, len);
    memset(line + 1 + len, ' ', (size_t)(LCD_COLS - 1 - len));
    line[LCD_COLS] = '\0';
    lcd_draw_str(0, (uint16_t)(row * LCD_CHAR_H), line, ui_color(role), ui_bg());
}

void app_terminal(const char *arg) {
    (void)arg;
    sys_clear();
    sys_print("Raw terminal mode\n\n");
    sys_print("Everything typed is echoed directly. Press Ctrl-X or Ctrl-C to exit.\n\n");
    while (1) {
        int ch = sys_getchar();
        if (ch == 0x18 || ch == 0x03) break;
        sys_putchar((char)ch);
    }
    sys_clear();
}

void app_cal(const char *arg) {
    char m_tok[16];
    char y_tok[16];
    const char *s = next_token(arg, m_tok, sizeof m_tok);
    next_token(s, y_tok, sizeof y_tok);

    int month = *m_tok ? atoi(m_tok) : build_month_local();
    int year = *y_tok ? atoi(y_tok) : build_year_local();

    if (month < 1 || month > 12 || year < 1) {
        print_line("usage: cal [month] [year]");
        return;
    }

    char line[80];
    snprintf(line, sizeof line, "%s %d", month_name_local(month), year);
    print_line(line);
    print_line("Su Mo Tu We Th Fr Sa");

    int dow = day_of_week_local(year, month, 1);
    int dim = days_in_month_local(month, year);
    char row[64];
    int pos = 0;
    row[0] = '\0';

    for (int i = 0; i < dow; i++) pos += snprintf(row + pos, sizeof row - pos, "   ");
    for (int d = 1; d <= dim; d++) {
        pos += snprintf(row + pos, sizeof row - pos, "%2d ", d);
        if ((dow + d) % 7 == 0 || d == dim) {
            row[pos] = '\0';
            print_line(row);
            pos = 0;
            row[0] = '\0';
        }
    }
    if (!*m_tok) print_line("Using the build month. Supply month and year to change it.");
}

/* Draw only segments whose state changed since the previous second. */
static void clock_digit(int x, int old, int digit) {
    static const uint8_t masks[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    static const uint8_t bars[7][4] = {
        {6, 0, 24, 5}, {31, 6, 5, 28}, {31, 41, 5, 28}, {6, 70, 24, 5},
        {0, 41, 5, 28}, {0, 6, 5, 28}, {6, 35, 24, 5},
    };
    unsigned changed = masks[digit] ^ (old < 0 ? 0 : masks[old]);
    for (int i = 0; i < 7; i++) {
        if (!(changed & (1u << i))) continue;
        const uint8_t *bar = bars[i];
        uint32_t color = masks[digit] & (1u << i) ? ui_color(UI_TEXT) : ui_bg();
        lcd_fill_rect(x + bar[0], 96 + bar[1], bar[2], bar[3], color);
    }
}

void app_clock(const char *arg) {
    (void)arg;
    static int offset_minutes;
    static const char *const weekdays[] = {
        "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday",
    };
    static const int positions[] = {18, 60, 121, 163, 224, 266};
    ui_set_fullscreen(true);
    for (;;) {
        ui_clear();
        ui_header("Clock", "24-hour");
        ui_footer("C Calendar  Q Quit  Esc Back");
#ifdef PICO_CYW43_SUPPORTED
        system_row(17, "N Sync network time (UTC)", UI_TEXT);
#endif
        char line[48];
        int year = 0, month = 0, day = 0, last_day = 0;
        int previous[6] = {-1, -1, -1, -1, -1, -1};
        int64_t last_second = -1;
        bool ready = sys_rtc_is_set();
        if (ready) {
            for (int x = 105; x <= 208; x += 103) {
                lcd_fill_rect(x, 116, 7, 7, ui_color(UI_TEXT));
                lcd_fill_rect(x, 145, 7, 7, ui_color(UI_TEXT));
            }
            int magnitude = abs(offset_minutes);
            snprintf(line, sizeof line, "System time %c%02d:%02d", offset_minutes < 0 ? '-' : '+',
                     magnitude / 60, magnitude % 60);
            system_row(14, line, UI_TEXT);
            system_row(16, "Left/Right 1 hour   Up/Down 15 min", UI_TEXT);
        } else {
            system_row(6, "Clock is unset", UI_TEXT);
            system_row(8, "Set from the shell with", UI_TEXT);
            system_row(9, "date YYYY-MM-DD HH:MM:SS", UI_TEXT);
        }
        for (;;) {
            watchdog_update();
            int64_t now = sys_now_epoch_ms() + (int64_t)offset_minutes * 60000;
            if (ready && now / 1000 != last_second) {
                int h, m, s;
                datetime_epoch_ms_to_ymd(now, &year, &month, &day, &h, &m, &s);
                if (day != last_day) {
                    snprintf(line, sizeof line, "%s, %s %d, %d",
                             weekdays[day_of_week_local(year, month, day)],
                             month_name_local(month), day, year);
                    system_row(3, line, UI_TEXT);
                    last_day = day;
                }
                int digits[] = {h / 10, h % 10, m / 10, m % 10, s / 10, s % 10};
                for (int i = 0; i < 6; i++) {
                    clock_digit(positions[i], previous[i], digits[i]);
                    previous[i] = digits[i];
                }
                last_second = now / 1000;
            }
            int ch = system_poll_key();
            if (ch == 'q' || ch == 'Q' || ch == 3 || ch == 27 || ch == 24) {
                ui_set_fullscreen(false);
                sys_clear();
                return;
            }
#ifdef PICO_CYW43_SUPPORTED
            if (ch == 'n' || ch == 'N') {
                ui_clear();
                net_app_ntp("pool.ntp.org");
                ui_footer("Press any key for Clock");
                kbd_clear_repeat();
                (void)sys_getchar();
                break;
            }
#endif
            if (ready && (ch == 'c' || ch == 'C')) {
                snprintf(line, sizeof line, "%d %d", month, year);
                ui_clear();
                ui_header("Calendar", "");
                app_cal(line);
                ui_footer("Press any key for Clock");
                kbd_clear_repeat();
                (void)sys_getchar();
                break;
            }
            if (ready && ch >= 0xB4 && ch <= 0xB7) {
                static const int steps[] = {-15, 15, -60, 60};
                int next = offset_minutes + steps[ch - 0xB4];
                if (next >= -720 && next <= 840) offset_minutes = next;
                break;
            }
            sleep_ms(50);
        }
    }
}

/* Each column follows the historical shortcut order. */
static const struct {
    char key;
    const char *label;
    const char *command;
} dashboard_items[] = {
    {'B', "Browse files", "browse"}, {'N', "Notes", "notes"},
    {'D', "Tasks", "todo"},          {'P', "Planner", "planner"},
    {'J', "Journal", "journal"},     {'U', "Habits", "habits"},
    {'M', "Bookmarks", "bookmarks"},
    {'G', "Games", "games"},         {'Y', "Sprite editor", "sprite"},
    {'Z', "Terminal", "term"},       {'C', "Calculator", "calc"},
    {'S', "Samples", "samples"},     {'T', "Clock", "clock"},
    {'H', "Home launcher", "home"},
};

enum { DASH_ROWS = 7, DASH_COUNT = sizeof dashboard_items / sizeof dashboard_items[0] };
_Static_assert(DASH_COUNT == 2 * DASH_ROWS, "dashboard needs two full columns");

static void dashboard_item(int index, bool selected) {
    char line[20];
    snprintf(line, sizeof line, "%c[%c] %-13.13s", selected ? '>' : ' ',
             dashboard_items[index].key, dashboard_items[index].label);
    int col = index / DASH_ROWS * (LCD_COLS / 2);
    int row = 4 + 2 * (index % DASH_ROWS);
    lcd_draw_str(col * LCD_CHAR_W, row * LCD_CHAR_H, line,
                 ui_color(selected ? UI_SELECT_TEXT : UI_TEXT),
                 selected ? ui_color(UI_SELECT_BG) : ui_bg());
}

static int dashboard_choose(int sel, bool desktop) {
    const app_settings_state_t *settings = app_settings_get();
    char battery[8], uptime[16], line[LCD_COLS + 1];
    clockface_battery(kbd_battery_percent(), battery, sizeof battery);
    clockface_hms(sys_time_ms(), uptime, sizeof uptime);
    snprintf(line, sizeof line, "Battery %-4.4s        Uptime %.11s", battery, uptime);
    ui_clear();
    if (desktop) {
        const char *link = "No radio";
#ifdef PICO_CYW43_SUPPORTED
        link = net_is_connected() ? "Online" : "Offline";
#endif
        ui_header("Burrows Micro", link);
        if (sys_rtc_is_set()) {
            int y, mo, d, h, m, s;
            datetime_epoch_ms_to_ymd(sys_now_epoch_ms(), &y, &mo, &d, &h, &m, &s);
            snprintf(line, sizeof line, "Battery %.4s    %02d:%02d    Tab recent", battery,h,m);
        } else snprintf(line,sizeof line,"%.4s   Up %.11s   Tab recent",battery,uptime);
    } else ui_header("Dashboard", *settings->device_name ? settings->device_name : "Satchel/OS");
    system_row(1, line, UI_TEXT);
    system_row(3, "FILES & ORGANIZER   TOOLS & APPS", UI_ACCENT);
    for (int i = 0; i < DASH_COUNT; i++) dashboard_item(i, i == sel);
    ui_footer(desktop ? "Arrows  Enter open  Esc RASH" : "Arrows  Enter open  Esc/Ctrl-X back");

    for (;;) {
        int ch = sys_getchar();
        if (ch == 0x1B || ch == 0x18 || ch == 3 || ch == 'q' || ch == 'Q') return -1;
        if (desktop && ch == '\t') return DASH_COUNT;
        if (ch == '\r' || ch == '\n') return sel;
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        for (int i = 0; i < DASH_COUNT; i++) {
            if (ch == dashboard_items[i].key) return i;
        }
        int next = sel;
        if ((ch == 0xB5 || ch == 0x10 || ch == 'K' || ch == 'W') && sel > 0) next--;
        if ((ch == 0xB4 || ch == 0x0E) && sel + 1 < DASH_COUNT) next++;
        if (ch == 0xB6 && sel >= DASH_ROWS) next -= DASH_ROWS;
        if (ch == 0xB7 && sel < DASH_ROWS) next += DASH_ROWS;
        if (next != sel) {
            dashboard_item(sel, false);
            dashboard_item(next, true);
            sel = next;
        }
    }
}

static void dashboard_games(void) {
    static const char *const labels[] = {
        "1  Dice rolls", "2  Coin flips", "3  Guess the number",
        "4  Snake", "5  HB Tetris", "6  HB Galaga",
    };
    static const char *const commands[] = {"dice", "coin", "guess", "snake", "tetris", "galaga"};
    int selected = 0;
    for (;;) {
        selected = ui_menu_accel("Games", "1-6", labels, "123456", 6, selected);
        if (selected < 0) return;
        ui_clear();
        app_run(commands[selected], "");
        if (selected < 3) {
            print_line("Press a key to return to Games");
            (void)sys_getchar();
        }
    }
}

/* Both menus must leave one-shot output visible until dismissed. */
static void dispatch_menu_item(const char *command) {
    kbd_suppress_held();
    if (strcmp(command, "games") == 0) {
        dashboard_games();
        return;
    }
    bool report = launcher_is_report(command);
    if (report) {
        ui_set_fullscreen(true);
        sys_more_set(true);
    }
    bool found = true;
    if (strcmp(command, "sysinfo") == 0) {
        sys_show_info();
    } else {
        const char *options = strcmp(command, "term") == 0 ? "-e" : "";
        found = app_run(command, options) || mapp_run(command);
    }
    bool dismissed = report && _sys_more_abort;
    if (report) sys_more_set(false);
    if (!found) ui_error("launcher", "that app is not available");
    if ((report && !dismissed) || !found) {
        ui_footer("Enter / Esc / Ctrl-X / Q  Back");
        for (;;) {
            int key = sys_getchar();
            if (key == '\r' || key == '\n' || key == 27 || key == 24 ||
                key == 3 || key == 'q' || key == 'Q') break;
        }
        kbd_suppress_held();
    }
    if (report) ui_set_fullscreen(false);
}

void app_dashboard(const char *arg) {
    bool desktop = arg && strcmp(arg,"burrows")==0;
    int sel = 0, recent[DASH_COUNT], used = 0;
    for (;;) {
        ui_set_fullscreen(true);
        int pick = dashboard_choose(sel,desktop);
        if (pick == DASH_COUNT) {
            if (!used) { ui_notify("No recent apps"); continue; }
            const char *names[DASH_COUNT];
            for(int i=0;i<used;i++) names[i]=dashboard_items[recent[i]].label;
            int hit=ui_menu("Recent apps","Enter reopen",names,used,0);
            if (hit<0 || hit>=used) continue;
            pick=recent[hit];
        }
        sel=pick;
        if (desktop && sel>=0) {
            int i=0;
            while(i<used && recent[i]!=sel) ++i;
            if(i==used) ++used;
            while(i>0) { recent[i]=recent[i-1]; --i; }
            recent[0]=sel;
        }
        /* Clear all 20 rows before the status bar reserves the last row. */
        if (sel >= 0) ui_clear();
        ui_set_fullscreen(false);
        if (sel < 0) break;
        dispatch_menu_item(dashboard_items[sel].command);
    }
    sys_clear();
}

/* ---- Home launcher ---------------------------------------------------- */

#define RECENTS_PATH "/RECENTS.TXT"

/* Built-in entries. The command is what the launcher dispatches, so it must
   match the app table in apps.c. */
static const launcher_item_t _launcher_builtins[] = {
    { "Dashboard", "dashboard", LAUNCHER_CAT_SYSTEM, "*" },
    { "File browser", "browse", LAUNCHER_CAT_FILES, "/" },
    { "Notes", "notes", LAUNCHER_CAT_NOTES, "n" },
    { "Todo", "todo", LAUNCHER_CAT_NOTES, "t" },
    { "Planner", "planner", LAUNCHER_CAT_NOTES, "p" },
    { "Journal", "journal", LAUNCHER_CAT_NOTES, "j" },
    { "Habits", "habits", LAUNCHER_CAT_NOTES, "h" },
    { "Bookmarks", "bookmarks", LAUNCHER_CAT_NOTES, "b" },
    { "Calculator", "calc", LAUNCHER_CAT_TOOLS, "+" },
    { "Sprite editor", "sprite", LAUNCHER_CAT_TOOLS, "#" },
    { "Samples", "samples", LAUNCHER_CAT_TOOLS, "?" },
    { "System info", "sysinfo", LAUNCHER_CAT_SYSTEM, "!" },
    { "Settings", "settings", LAUNCHER_CAT_SYSTEM, "=" },
    { "BASIC", "basic", LAUNCHER_CAT_LANG, ">" },
    { "Tiny C", "tcc", LAUNCHER_CAT_LANG, ">" },
    { "HB PILOT", "pilot", LAUNCHER_CAT_LANG, ">" },
    { "Forth", "forth", LAUNCHER_CAT_LANG, ">" },
    { "Games", "games", LAUNCHER_CAT_GAMES, "o" },
    { "Clock", "clock", LAUNCHER_CAT_SYSTEM, ":" },
    { "Terminal", "term", LAUNCHER_CAT_HARDWARE, "|" },
    { "Hardware", "hw", LAUNCHER_CAT_HARDWARE, "~" },
    { "Packages", "mpkg", LAUNCHER_CAT_HARDWARE, "%" },
};

static launcher_recents_t _recents;

static void _recents_load(void) {
    launcher_recents_clear(&_recents);
    char text[256];
    int n = sys_fread(RECENTS_PATH, text, sizeof text);
    if (n > 0) launcher_recents_parse(&_recents, text, (size_t)n);
}

static void _recents_save(void) {
    char text[256];
    size_t len = launcher_recents_serialize(&_recents, text, sizeof text);
    if (len > 0) (void)write_text_file(RECENTS_PATH, text, "recents");
}

void app_home(const char *arg) {
    (void)arg;
    static launcher_item_t items[LAUNCHER_MAX_ITEMS];
    static launcher_hit_t hits[LAUNCHER_MAX_ITEMS];
    static ui_launcher_row_t rows[LAUNCHER_MAX_ITEMS];

    const size_t builtin_count = sizeof _launcher_builtins / sizeof _launcher_builtins[0];
    size_t count = 0;
    for (size_t i = 0; i < builtin_count && count < LAUNCHER_MAX_ITEMS; i++)
        items[count++] = _launcher_builtins[i];

    /* Append everything discovered in /apps. */
    const int discovered = mapp_discover();
    const uint32_t app_count = discovered > 0 ? (uint32_t)discovered : 0;
    bool truncated = false;
    for (uint32_t i = 0; i < app_count; i++) {
        const mapp_app_t *app = mapp_catalog_get(i);
        if (!app) continue;
        if (count >= LAUNCHER_MAX_ITEMS) {
            truncated = true;
            break;
        }
        launcher_item_t *slot = &items[count++];
        snprintf(slot->title, sizeof slot->title, "%.*s", (int)sizeof slot->title - 1, app->title);
        snprintf(slot->command, sizeof slot->command, "%.*s",
                 (int)sizeof slot->command - 1, app->filename);
        /* Trim the extension so the command matches `mapp_run`. */
        char *dot = strrchr(slot->command, '.');
        if (dot) *dot = '\0';
        slot->category = LAUNCHER_CAT_APPS;
        slot->icon = ".";
    }

    if (discovered < 0) ui_warn("SD /apps unavailable");
    else if (mapp_catalog_truncated() || truncated)
        ui_warn("launcher: some apps are not shown");

    _recents_load();

    char query[24];
    query[0] = '\0';
    int selected = 0;

    for (;;) {
        size_t shown = launcher_filter(items, count, query, hits, LAUNCHER_MAX_ITEMS);

        /* With no query, recently used entries float to the top. With a
           query, the fuzzy ranking is what the user asked for. */
        if (!*query) {
            launcher_hit_t ordered[LAUNCHER_MAX_ITEMS];
            size_t used = 0;
            for (uint8_t r = 0; r < _recents.count; r++) {
                for (size_t i = 0; i < shown; i++) {
                    if (strcmp(items[hits[i].index].command, _recents.entry[r].command) == 0) {
                        ordered[used++] = hits[i];
                        break;
                    }
                }
            }
            for (size_t i = 0; i < shown && used < LAUNCHER_MAX_ITEMS; i++) {
                bool already = false;
                for (size_t j = 0; j < used; j++) {
                    if (ordered[j].index == hits[i].index) {
                        already = true;
                        break;
                    }
                }
                if (!already) ordered[used++] = hits[i];
            }
            memcpy(hits, ordered, used * sizeof ordered[0]);
            shown = used;
        }

        size_t row_count = 0;
        for (size_t i = 0; i < shown && row_count < LAUNCHER_MAX_ITEMS; i++) {
            const launcher_item_t *item = &items[hits[i].index];
            rows[row_count].title = item->title;
            rows[row_count].icon = item->icon;
            rows[row_count].tag = launcher_category_tag(item->category);
            row_count++;
        }
        if (row_count == 0) {
            /* Nothing matches: keep the query visible so the user can edit
               it, with a single explanatory row. */
            rows[0].title = "no match";
            rows[0].icon = " ";
            rows[0].tag = "";
            row_count = 1;
        }

        bool query_changed = false;
        ui_launcher_t view = {
            .row = rows,
            .count = (int)row_count,
            .query = query,
            .selected = selected,
            .query_changed = &query_changed,
            .query_out = query,
            .query_capacity = sizeof query,
        };
        int choice = ui_launcher(&view);
        selected = view.selected;

        if (query_changed) {
            /* The row set changed under the cursor; start from the best
               match rather than an index that may no longer exist. */
            selected = 0;
            continue;
        }
        if (choice < 0) break;
        /* The placeholder row is not an app. */
        if (shown == 0) continue;

        const launcher_item_t *chosen = &items[hits[choice].index];
        char command[LAUNCHER_COMMAND_MAX];
        snprintf(command, sizeof command, "%s", chosen->command);
        if (launcher_recents_push(&_recents, command)) _recents_save();

        sys_clear();
        dispatch_menu_item(command);
        sys_clear();
        /* Back in the launcher: forget the query but keep the selection. */
        query[0] = '\0';
    }

    sys_clear();
}

void app_sysmon(const char *arg) {
    (void)arg;
    ui_set_fullscreen(true);
    for (;;) {
        int pct = kbd_battery_percent();
        char value[96];
        ui_clear();
        const app_settings_state_t *settings = app_settings_get();
        ui_header(*settings->device_name ? settings->device_name : "Satchel/OS", "system");

        ui_label_value("battery", pct >= 0 ? "present" : "unknown");
        if (pct >= 0) {
            snprintf(value, sizeof value, "%d%%", pct);
            ui_label_value("charge", value);
        }
        clockface_hms(sys_time_ms(), value, sizeof value);
        ui_label_value("uptime", value);
        ui_label_value("cwd", _sys_cwd);
        snprintf(value, sizeof value, "%dx%d chars", sys_getscreenw(), sys_getscreenh());
        ui_label_value("screen", value);
        ui_footer("R Refresh  D Dashboard  Q Quit");

        int ch = sys_getchar();
        if (ch == 'q' || ch == 'Q' || ch == 0x03) break;
        if (ch == 'd' || ch == 'D') {
            app_dashboard(NULL);
            ui_set_fullscreen(true);
        }
    }
    ui_set_fullscreen(false);
    sys_clear();
}

void app_sleep_ms(const char *arg) {
    const char *s = skip_ws(arg);
    char *endptr = NULL;
    long ms = strtol(s, &endptr, 10);
    if (!*s || endptr == s || ms < 0) {
        print_line("usage: sleep MS");
        return;
    }
    sys_sleep((uint32_t)ms);
}

void app_id(const char *arg) {
    (void)arg;
    print_line("uid=0(picocalc) gid=0(picocalc) groups=0(picocalc)");
}

/* Stopwatch — Space=start/stop, L=lap, R=reset, Q=quit */
#define STOPWATCH_LAPS_MAX 6

void app_stopwatch(const char *arg) {
    (void)arg;
    bool running = false;
    uint32_t start_ms = 0;
    uint32_t accum_ms = 0;
    uint32_t laps[STOPWATCH_LAPS_MAX];
    int laps_shown = 0;
    int lap_serial = 0;
    bool redraw_laps = false;

    ui_set_fullscreen(true);
    ui_clear();
    ui_header("Stopwatch", "Space start/stop");
    ui_footer("Space start/stop  L lap  R reset  Q quit");

    for (;;) {
        uint32_t now = running ? (sys_time_ms() - start_ms + accum_ms) : accum_ms;
        char value[24];
        char line[48];
        clockface_elapsed(now, value, sizeof value);
        snprintf(line, sizeof line, "%s  %s", value, running ? "RUN " : "STOP");
        system_row(2, line, UI_ACCENT);

        if (redraw_laps) {
            redraw_laps = false;
            for (int i = 0; i < STOPWATCH_LAPS_MAX; i++) {
                if (i >= laps_shown) {
                    system_row(4 + i, "", UI_MUTED);
                    continue;
                }
                clockface_elapsed(laps[i], value, sizeof value);
                snprintf(line, sizeof line, "lap %2d  %s", lap_serial - laps_shown + 1 + i,
                         value);
                system_row(4 + i, line, UI_MUTED);
            }
        }

        int ch = system_poll_key();
        if (ch == 'q' || ch == 'Q' || ch == 0x03) break;
        if (ch == ' ') {
            if (running) {
                accum_ms = now;
                running = false;
            } else {
                start_ms = sys_time_ms();
                running = true;
            }
        } else if (ch == 'r' || ch == 'R') {
            running = false;
            accum_ms = 0;
            laps_shown = 0;
            lap_serial = 0;
            redraw_laps = true;
        } else if (ch == 'l' || ch == 'L') {
            lap_serial++;
            if (laps_shown < STOPWATCH_LAPS_MAX) {
                laps[laps_shown++] = now;
            } else {
                memmove(laps, laps + 1, (STOPWATCH_LAPS_MAX - 1) * sizeof laps[0]);
                laps[STOPWATCH_LAPS_MAX - 1] = now;
            }
            redraw_laps = true;
        }
        sleep_ms(50);
    }
    ui_set_fullscreen(false);
    sys_clear();
}

/* Pomodoro timer — 25 min work / 5 min break, Q quits early. */
void app_pomodoro(const char *arg) {
    int work_min = 25, break_min = 5;
    if (arg && *arg) {
        char *end = NULL;
        long w = strtol(arg, &end, 10);
        if (w >= 1 && w <= 120) work_min = (int)w;
        if (end && *end) {
            long b = strtol(end, &end, 10);
            if (b >= 1 && b <= 60) break_min = (int)b;
        }
    }

    ui_set_fullscreen(true);
    for (int round = 1;; round++) {
        for (int phase = 0; phase < 2; phase++) {
            int total = (phase == 0 ? work_min : break_min) * 60;
            const char *label = (phase == 0) ? "WORK" : "BREAK";
            char header[32];
            snprintf(header, sizeof header, "Pomodoro #%d  %s", round, label);
            ui_clear();
            ui_header(header, "q quit");
            ui_footer("Q Quit  Backlight flashes at each phase change");

            uint32_t start = sys_time_ms();
            for (;;) {
                uint32_t elapsed = (sys_time_ms() - start) / 1000U;
                if ((int)elapsed >= total) break;
                int rem = total - (int)elapsed;
                char value[16];
                char line[56];
                clockface_countdown((uint32_t)rem, value, sizeof value);
                snprintf(line, sizeof line, "%s remaining  %d min total", value, total / 60);
                system_row(3, line, UI_ACCENT);

                int ch = system_poll_key();
                if (ch == 'q' || ch == 'Q' || ch == 0x03) {
                    ui_set_fullscreen(false);
                    sys_clear();
                    return;
                }
                sleep_ms(250);
            }

            /* Beep three times via backlight flash */
            for (int i = 0; i < 3; i++) {
                kbd_set_backlight(0);
                sleep_ms(120);
                kbd_set_backlight(255);
                sleep_ms(120);
            }
            system_row(5, phase == 0 ? "** Take a break! **" : "** Back to work! **",
                       UI_SUCCESS);
            sleep_ms(1500);
        }
    }
}
