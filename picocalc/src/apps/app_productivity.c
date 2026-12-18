/*
 * apps/app_productivity.c — Notes, tasks, planner, journal, habits, bookmarks.
 */
#include "apps.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/app_internal.h"
#include "core/legacy_text.h"
#include "core/organizer.h"
#include "syscall.h"
#include "ui/ui.h"

#define TODO_FILE        "/TODO.TXT"
#define PLANNER_FILE     "/PLANNER.TXT"
#define BOOKMARKS_FILE   "/BOOKMARKS.CFG"
#define JOURNAL_FILE     "/JOURNAL.TXT"
#define HABITS_FILE      "/HABITS.CFG"
#define TODO_ITEMS_MAX   ORG_TODO_ITEMS_MAX
#define PLANNER_ITEMS_MAX ORG_PLANNER_ITEMS_MAX
#define JOURNAL_ITEMS_MAX ORG_JOURNAL_ITEMS_MAX
#define JOURNAL_TEXT_MAX_ENTRY 128
#define BOOKMARKS_MAX    ORG_BOOKMARKS_MAX
#define HABITS_MAX       ORG_HABITS_MAX

_Static_assert(ORG_TOKEN_MAX == APP_TOKEN_MAX, "organizer and app token sizes must match");

typedef org_todo_t todo_item_t;
typedef org_planner_t planner_item_t;
typedef org_bookmark_t bookmark_item_t;
typedef org_journal_t journal_item_t;
typedef org_habit_t habit_item_t;

/* One scratch arena keeps the organizer collections off the 4 KB shell
   stack; peak RAM is the largest collection rather than their sum. */
typedef union {
    todo_item_t todos[TODO_ITEMS_MAX];
    planner_item_t planner[PLANNER_ITEMS_MAX];
    journal_item_t journal[JOURNAL_ITEMS_MAX];
    bookmark_item_t bookmarks[BOOKMARKS_MAX];
    habit_item_t habits[HABITS_MAX];
} organizer_store_t;

static organizer_store_t g_organizer_store;

/* Report refusal without writing the original file. The shell's edit
   command remains available for deliberate repairs or export. */
static int productivity_read(const char *path, char *buf, size_t cap) {
    int n = legacy_text_read(path, buf, cap);
    if (n < 0) {
        char out[128];
        const char *reason = n == LEGACY_TEXT_TOO_LARGE ? "file exceeds capacity" :
                             n == LEGACY_TEXT_BINARY ? "embedded NUL" : "read failed";
        snprintf(out, sizeof out, "%s: %s; original left unchanged", path, reason);
        print_line(out);
    }
    return n;
}

static int productivity_invalid(const char *path) {
    char out[128];
    snprintf(out, sizeof out, "%s: invalid or excess records; original left unchanged", path);
    print_line(out);
    return -1;
}

static int productivity_parsed(int result, const char *path) {
    return result < 0 ? productivity_invalid(path) : result;
}

/* Write g_app_io_buf to path, reporting the reason without touching the
   original file when the document cannot be serialized. */
static bool productivity_save(const char *path, int written, const char *label) {
    char out[128];
    if (written == ORG_ERR_COMMENTS) {
        snprintf(out, sizeof out, "%s: comments exceed preservation capacity", label);
        print_line(out);
        return false;
    }
    if (written < 0) {
        const char *reason = written == ORG_ERR_SPACE ? "file too large to save"
                                                      : "cannot encode records";
        snprintf(out, sizeof out, "%s: %s", label, reason);
        print_line(out);
        return false;
    }
    if (sys_fwrite(path, g_app_io_buf, (uint32_t)written) < 0) {
        snprintf(out, sizeof out, "%s: save failed", label);
        print_line(out);
        return false;
    }
    return true;
}

static int habits_load(habit_item_t *items, int max_items);

static int todo_load(todo_item_t *items, int max_items) {
    char *buf = (char *)g_app_io_buf;
    int n = productivity_read(TODO_FILE, buf, APP_READ_MAX + 1);
    if (n < 0) return n;
    return productivity_parsed(org_todo_parse(buf, (size_t)n, items, max_items), TODO_FILE);
}

static bool todo_save(const todo_item_t *items, int count) {
    int written = org_todo_write(items, count, (char *)g_app_io_buf, APP_READ_MAX + 1);
    return productivity_save(TODO_FILE, written, "todo");
}

static void todo_show(const todo_item_t *items, int count) {
    if (count == 0) {
        print_line("todo: no tasks yet");
        return;
    }

    int open_count = 0;
    for (int i = 0; i < count; i++) {
        char out[160];
        snprintf(out, sizeof out, "%2d. [%c] %.100s", i + 1, items[i].done ? 'x' : ' ', items[i].text);
        print_line(out);
        if (!items[i].done) open_count++;
    }

    char out[96];
    snprintf(out, sizeof out, "%d total, %d open", count, open_count);
    print_line(out);
}

void app_todo(const char *arg) {
    todo_item_t *items = g_organizer_store.todos;
    char cmd[APP_TOKEN_MAX];
    const char *s = next_token(arg, cmd, sizeof cmd);
    int count = todo_load(items, TODO_ITEMS_MAX);
    if (count < 0) return;

    if (!*cmd || ci_eq(cmd, "list")) {
        app_draw_header("Todo");
        todo_show(items, count);
        print_line("Usage: todo add TEXT | done N | undo N | del N | next | purge | edit");
        return;
    }

    if (ci_eq(cmd, "add")) {
        const char *text = skip_ws(s);
        if (!organizer_field(text, sizeof items[0].text, false)) {
            print_line("todo: text empty or too long");
            return;
        }
        if (count >= TODO_ITEMS_MAX) {
            print_line("todo: task list is full");
            return;
        }
        items[count].done = false;
        copy_cstr(items[count].text, sizeof items[count].text, text);
        if (todo_save(items, count + 1)) print_line("todo: task added");
        return;
    }

    if (ci_eq(cmd, "next")) {
        for (int i = 0; i < count; i++) {
            if (!items[i].done) {
                char out[160];
                snprintf(out, sizeof out, "next: %d. %.100s", i + 1, items[i].text);
                print_line(out);
                return;
            }
        }
        print_line("todo: nothing pending");
        return;
    }

    if (ci_eq(cmd, "edit")) {
        app_edit(TODO_FILE);
        return;
    }

    if (ci_eq(cmd, "purge") || ci_eq(cmd, "clean")) {
        int kept_count = 0;
        for (int i = 0; i < count; i++) {
            if (!items[i].done) items[kept_count++] = items[i];
        }
        if (todo_save(items, kept_count)) print_line("todo: completed items removed");
        return;
    }

    if (ci_eq(cmd, "done") || ci_eq(cmd, "undo") || ci_eq(cmd, "del") || ci_eq(cmd, "rm")) {
        char numtok[16];
        next_token(s, numtok, sizeof numtok);
        int idx = organizer_index(numtok, count);
        if (idx < 0 || idx >= count) {
            print_line("usage: todo done N | undo N | del N");
            return;
        }

        if (ci_eq(cmd, "done")) {
            items[idx].done = true;
            if (todo_save(items, count)) print_line("todo: task completed");
        } else if (ci_eq(cmd, "undo")) {
            items[idx].done = false;
            if (todo_save(items, count)) print_line("todo: task reopened");
        } else {
            for (int i = idx; i + 1 < count; i++) items[i] = items[i + 1];
            if (todo_save(items, count - 1)) print_line("todo: task deleted");
        }
        return;
    }

    print_line("usage: todo [list|add|done|undo|del|next|purge|edit]");
}

void app_notes(const char *arg) {
    char path[APP_TOKEN_MAX];
    next_token(arg, path, sizeof path);
    if (!*path) {
        const app_settings_state_t *st = app_settings_get();
        copy_cstr(path, sizeof path, *st->notes_path ? st->notes_path : "/NOTES.TXT");
    }

    app_draw_header("Notes");
    print_line("Opening notes file...");
    app_edit(path);
}

static void planner_today_string(char *out, size_t out_sz) {
    int year = build_year_local();
    int month = build_month_local();
    int day = build_day_local();
    if (year < 0) year = 0;
    if (year > 9999) year %= 10000;
    if (month < 1) month = 1;
    if (month > 12) month = 12;
    if (day < 1) day = 1;
    if (day > 31) day = 31;
    snprintf(out, out_sz, "%04d-%02d-%02d", year, month, day);
}

static bool planner_valid_date(const char *date) {
    return organizer_date(date, NULL);
}

static int planner_load(planner_item_t *items, int max_items) {
    char *buf = (char *)g_app_io_buf;
    int n = productivity_read(PLANNER_FILE, buf, APP_READ_MAX + 1);
    if (n < 0) return n;
    return productivity_parsed(org_planner_parse(buf, (size_t)n, items, max_items), PLANNER_FILE);
}

static void planner_sort(planner_item_t *items, int count) {
    for (int i = 1; i < count; i++) {
        planner_item_t key = items[i];
        int j = i - 1;
        while (j >= 0) {
            int cmp = strcmp(key.date, items[j].date);
            if (cmp == 0) cmp = str_casecmp_local(key.text, items[j].text);
            if (cmp >= 0) break;
            items[j + 1] = items[j];
            j--;
        }
        items[j + 1] = key;
    }
}

static bool planner_save(planner_item_t *items, int count) {
    planner_sort(items, count);
    int written = org_planner_write(items, count, (char *)g_app_io_buf, APP_READ_MAX + 1);
    return productivity_save(PLANNER_FILE, written, "planner");
}

static void planner_show(const planner_item_t *items, int count, const char *prefix) {
    int shown = 0;
    for (int i = 0; i < count; i++) {
        if (prefix && *prefix && strncmp(items[i].date, prefix, strlen(prefix)) != 0) continue;
        char out[160];
        snprintf(out, sizeof out, "%2d. %s  %.96s", i + 1, items[i].date, items[i].text);
        print_line(out);
        shown++;
    }
    if (shown == 0) print_line("planner: no matching entries");
}

static int planner_import_file(const char *path, planner_item_t *items,
                              int *count) {
    fat_file_t file;
    char *buf = (char *)g_app_io_buf;
    if (fat_open(path, &file) != FAT_OK) return -1;
    if (file.size > APP_READ_MAX) return -2;

    int32_t n = fat_read(&file, buf, APP_READ_MAX);
    if (n < 0 || (uint32_t)n != file.size) return -1;
    if (memchr(buf, '\0', (size_t)n)) return -3;
    buf[n] = '\0';

    int imported = 0;
    char *saveptr = NULL;
    for (char *line = strtok_r(buf, "\n", &saveptr); line;
         line = strtok_r(NULL, "\n", &saveptr)) {
        rtrim_in_place(line);
        char *record = (char *)skip_ws(line);
        if (!*record || *record == '#') continue;
        char *sep = strchr(record, '|');
        if (!sep) return -3;
        *sep++ = '\0';
        rtrim_in_place(record);
        sep = (char *)skip_ws(sep);
        if (!planner_valid_date(record) || !*sep ||
            strlen(sep) >= sizeof items[0].text) return -3;

        bool duplicate = false;
        for (int i = 0; i < *count; i++) {
            if (strcmp(items[i].date, record) == 0 &&
                strcmp(items[i].text, sep) == 0) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        if (*count >= PLANNER_ITEMS_MAX) return -4;
        copy_cstr(items[*count].date, sizeof items[*count].date, record);
        copy_cstr(items[*count].text, sizeof items[*count].text, sep);
        (*count)++;
        imported++;
    }
    return imported;
}

void app_planner_remind(void) {
    static char reminded_date[16];
    if (!sys_rtc_is_set()) return;

    char today[16];
    planner_today_string(today, sizeof today);
    if (strcmp(today, reminded_date) == 0) return;

    planner_item_t *items = g_organizer_store.planner;
    int count = planner_load(items, PLANNER_ITEMS_MAX);
    if (count < 0) return;
    int due = 0;
    for (int i = 0; i < count; i++)
        if (strcmp(items[i].date, today) == 0) due++;
    copy_cstr(reminded_date, sizeof reminded_date, today);
    if (due == 0) return;

    print_line("Planner reminder: today's entries");
    for (int i = 0; i < count; i++) {
        if (strcmp(items[i].date, today) != 0) continue;
        char out[160];
        snprintf(out, sizeof out, "  %s", items[i].text);
        print_line(out);
    }
}

void app_planner(const char *arg) {
    planner_item_t *items = g_organizer_store.planner;
    char cmd[APP_TOKEN_MAX];
    char tok[APP_TOKEN_MAX];
    char today[16];
    planner_today_string(today, sizeof today);
    const char *s = next_token(arg, cmd, sizeof cmd);
    int count = planner_load(items, PLANNER_ITEMS_MAX);
    if (count < 0) return;
    planner_sort(items, count);

    if (!*cmd || ci_eq(cmd, "list") || ci_eq(cmd, "all")) {
        app_draw_header("Planner");
        planner_show(items, count, "");
        print_line("Usage: planner add DATE TEXT | today | month YYYY-MM | del N | next | import FILE | export [FILE] | edit");
        return;
    }

    if (ci_eq(cmd, "today")) {
        planner_show(items, count, today);
        return;
    }

    if (ci_eq(cmd, "remind")) {
        if (!sys_rtc_is_set()) {
            print_line("planner: set the clock or sync time before reminders can run");
            return;
        }
        planner_show(items, count, today);
        return;
    }

    if (ci_eq(cmd, "export")) {
        char path[APP_TOKEN_MAX];
        const char *extra = next_token(s, path, sizeof path);
        if (*skip_ws(extra)) {
            print_line("usage: planner export [FILE]");
            return;
        }
        if (!*path) copy_cstr(path, sizeof path, "/PLANNER-EXPORT.TXT");
        char abs[APP_TOKEN_MAX];
        app_make_abs(path, abs, sizeof abs);

        char *buf = (char *)g_app_io_buf;
        size_t pos = 0;
        for (int i = 0; i < count; i++) {
            int wrote = snprintf(buf + pos, sizeof g_app_io_buf - pos, "%s|%s\n",
                                 items[i].date, items[i].text);
            if (wrote < 0 || (size_t)wrote >= sizeof g_app_io_buf - pos) {
                print_line("planner: export is too large");
                return;
            }
            pos += (size_t)wrote;
        }
        if (sys_fwrite(abs, buf, (uint32_t)pos) < 0) {
            print_line("planner: export write failed");
            return;
        }
        char msg[APP_TOKEN_MAX + 48];
        snprintf(msg, sizeof msg, "planner: exported %d entries to %s", count, abs);
        print_line(msg);
        return;
    }

    if (ci_eq(cmd, "import")) {
        char path[APP_TOKEN_MAX];
        const char *extra = next_token(s, path, sizeof path);
        if (!*path) {
            print_line("usage: planner import FILE");
            return;
        }
        if (*skip_ws(extra)) {
            print_line("usage: planner import FILE");
            return;
        }
        char abs[APP_TOKEN_MAX];
        app_make_abs(path, abs, sizeof abs);
        int imported = planner_import_file(abs, items, &count);
        if (imported < 0) {
            if (imported == -2) print_line("planner: import file exceeds the supported size");
            else if (imported == -3) print_line("planner: import rejected; expected DATE|TEXT records");
            else if (imported == -4) print_line("planner: import would exceed the schedule limit");
            else print_line("planner: cannot read import file");
            return;
        }
        if (!planner_save(items, count)) return;
        char msg[96];
        snprintf(msg, sizeof msg, "planner: imported %d new entr%s",
                 imported, imported == 1 ? "y" : "ies");
        print_line(msg);
        return;
    }

    if (ci_eq(cmd, "month")) {
        next_token(s, tok, sizeof tok);
        if (!*tok || strlen(tok) != 7 || tok[4] != '-') {
            print_line("usage: planner month YYYY-MM");
            return;
        }
        planner_show(items, count, tok);
        return;
    }

    if (ci_eq(cmd, "next")) {
        for (int i = 0; i < count; i++) {
            if (strcmp(items[i].date, today) >= 0) {
                char out[160];
                snprintf(out, sizeof out, "next: %.10s  %.96s", items[i].date, items[i].text);
                print_line(out);
                return;
            }
        }
        if (count > 0) {
            char out[160];
            snprintf(out, sizeof out, "latest: %.10s  %.96s", items[count - 1].date, items[count - 1].text);
            print_line(out);
        } else {
            print_line("planner: no entries yet");
        }
        return;
    }

    if (ci_eq(cmd, "edit")) {
        app_edit(PLANNER_FILE);
        return;
    }

    if (ci_eq(cmd, "add") || ci_eq(cmd, "note")) {
        char date[16];
        const char *text = NULL;

        if (ci_eq(cmd, "note")) {
            copy_cstr(date, sizeof date, today);
            text = skip_ws(s);
        } else {
            s = next_token(s, date, sizeof date);
            text = skip_ws(s);
        }

        if (!planner_valid_date(date) || !organizer_field(text, sizeof items[0].text, false)) {
            print_line("usage: planner add YYYY-MM-DD TEXT");
            return;
        }
        if (count >= PLANNER_ITEMS_MAX) {
            print_line("planner: schedule is full");
            return;
        }

        copy_cstr(items[count].date, sizeof items[count].date, date);
        copy_cstr(items[count].text, sizeof items[count].text, text);
        if (planner_save(items, count + 1)) print_line("planner: entry added");
        return;
    }

    if (ci_eq(cmd, "del") || ci_eq(cmd, "rm")) {
        next_token(s, tok, sizeof tok);
        int idx = organizer_index(tok, count);
        if (idx < 0 || idx >= count) {
            print_line("usage: planner del N");
            return;
        }
        for (int i = idx; i + 1 < count; i++) items[i] = items[i + 1];
        if (planner_save(items, count - 1)) print_line("planner: entry deleted");
        return;
    }

    print_line("usage: planner [list|add|today|remind|month|next|import|export|del|edit]");
}

static int bookmarks_load(bookmark_item_t *items, int max_items) {
    char *buf = (char *)g_app_io_buf;
    int n = productivity_read(BOOKMARKS_FILE, buf, APP_READ_MAX + 1);
    if (n < 0) return n;
    return productivity_parsed(org_bookmarks_parse(buf, (size_t)n, items, max_items),
                               BOOKMARKS_FILE);
}

static bool bookmarks_save(bookmark_item_t *items, int count) {
    int written = org_bookmarks_write(items, count, (char *)g_app_io_buf, APP_READ_MAX + 1);
    return productivity_save(BOOKMARKS_FILE, written, "bookmarks");
}

static void bookmarks_show(const bookmark_item_t *items, int count) {
    if (count == 0) {
        print_line("bookmarks: no saved entries");
        return;
    }
    for (int i = 0; i < count; i++) {
        char out[160];
        if (*items[i].cwd)
            snprintf(out, sizeof out, "%2d. %-12.12s -> %.60s [%.30s]", i + 1, items[i].label, items[i].target, items[i].cwd);
        else
            snprintf(out, sizeof out, "%2d. %-12.12s -> %.96s", i + 1, items[i].label, items[i].target);
        print_line(out);
    }
}

static int bookmarks_find(const bookmark_item_t *items, int count, const char *key) {
    if (!key || !*key) return -1;
    for (int i = 0; i < count; i++) {
        if (str_casecmp_local(items[i].label, key) == 0) return i;
    }
    return -1;
}

static void bookmarks_open_target(const char *target, const char *saved_cwd) {
    /* Restore CWD context if saved */
    char old_cwd[APP_TOKEN_MAX];
    bool restored = false;
    if (saved_cwd && *saved_cwd) {
        copy_cstr(old_cwd, sizeof old_cwd, _sys_cwd);
        if (fat_is_dir(saved_cwd) == FAT_OK) {
            copy_cstr(_sys_cwd, sizeof _sys_cwd, saved_cwd);
            restored = true;
        }
    }

    char cmdline[APP_TOKEN_MAX];
    char cmd[APP_TOKEN_MAX];
    copy_cstr(cmdline, sizeof cmdline, target ? target : "");
    const char *rest = next_token(cmdline, cmd, sizeof cmd);

    if (*cmd && app_dispatch_named(cmd, rest)) {
        if (restored) copy_cstr(_sys_cwd, sizeof _sys_cwd, old_cwd);
        return;
    }

    char abs[APP_TOKEN_MAX];
    app_make_abs(target, abs, sizeof abs);
    if (fat_is_dir(abs) == FAT_OK) {
        app_browse(abs);
        if (restored) copy_cstr(_sys_cwd, sizeof _sys_cwd, old_cwd);
        return;
    }

    fat_file_t f;
    if (fat_open(abs, &f) == FAT_OK) {
        documents_open(abs, abs, false);
        if (restored) copy_cstr(_sys_cwd, sizeof _sys_cwd, old_cwd);
        return;
    }

    if (restored) copy_cstr(_sys_cwd, sizeof _sys_cwd, old_cwd);
    print_line("bookmarks: target not found");
}

void app_bookmarks(const char *arg) {
    bookmark_item_t *items = g_organizer_store.bookmarks;
    char cmd[APP_TOKEN_MAX];
    char tok[APP_TOKEN_MAX];
    const char *s = next_token(arg, cmd, sizeof cmd);
    int count = bookmarks_load(items, BOOKMARKS_MAX);
    if (count < 0) return;

    if (!*cmd || ci_eq(cmd, "list") || ci_eq(cmd, "show")) {
        bookmarks_show(items, count);
        print_line("Usage: bookmarks add NAME TARGET | open N|NAME | del N|NAME | edit");
        return;
    }

    if (ci_eq(cmd, "add")) {
        char label[APP_TOKEN_MAX];
        s = next_token(s, label, sizeof label);
        const char *target = skip_ws(s);

        if (!*label) {
            print_line("usage: bookmarks add NAME TARGET");
            return;
        }
        if (!*target) target = _sys_cwd;
        if (!organizer_field(label, sizeof items[0].label, true) || label[0] == '#' ||
            !organizer_field(target, sizeof items[0].target, true) ||
            !organizer_field(_sys_cwd, sizeof items[0].cwd, true)) {
            print_line("bookmarks: invalid or overlong field");
            return;
        }

        int idx = bookmarks_find(items, count, label);
        if (idx < 0) {
            if (count >= BOOKMARKS_MAX) {
                print_line("bookmarks: list is full");
                return;
            }
            idx = count++;
        }
        copy_cstr(items[idx].label, sizeof items[idx].label, label);
        copy_cstr(items[idx].target, sizeof items[idx].target, target);
        copy_cstr(items[idx].cwd, sizeof items[idx].cwd, _sys_cwd);
        if (bookmarks_save(items, count)) print_line("bookmarks: saved");
        return;
    }

    if (ci_eq(cmd, "open") || ci_eq(cmd, "go") || ci_eq(cmd, "run")) {
        next_token(s, tok, sizeof tok);
        if (!*tok) {
            print_line("usage: bookmarks open N|NAME");
            return;
        }
        int idx = organizer_index(tok, count);
        if (idx < 0 || idx >= count) idx = bookmarks_find(items, count, tok);
        if (idx < 0 || idx >= count) {
            print_line("bookmarks: entry not found");
            return;
        }
        bookmarks_open_target(items[idx].target, items[idx].cwd);
        return;
    }

    if (ci_eq(cmd, "del") || ci_eq(cmd, "rm")) {
        next_token(s, tok, sizeof tok);
        if (!*tok) {
            print_line("usage: bookmarks del N|NAME");
            return;
        }
        int idx = organizer_index(tok, count);
        if (idx < 0 || idx >= count) idx = bookmarks_find(items, count, tok);
        if (idx < 0 || idx >= count) {
            print_line("bookmarks: entry not found");
            return;
        }
        for (int i = idx; i + 1 < count; i++) items[i] = items[i + 1];
        if (bookmarks_save(items, count - 1)) print_line("bookmarks: removed");
        return;
    }

    if (ci_eq(cmd, "edit")) {
        app_edit(BOOKMARKS_FILE);
        return;
    }

    print_line("usage: bookmarks [list|add|open|del|edit]");
}

static int journal_load(journal_item_t *items, int max_items) {
    char *buf = (char *)g_app_io_buf;
    int n = productivity_read(JOURNAL_FILE, buf, APP_READ_MAX + 1);
    if (n < 0) return n;
    return productivity_parsed(org_journal_parse(buf, (size_t)n, items, max_items), JOURNAL_FILE);
}

static void journal_sort(journal_item_t *items, int count) {
    for (int i = 1; i < count; i++) {
        journal_item_t key = items[i];
        int j = i - 1;
        while (j >= 0) {
            int cmp = strcmp(key.date, items[j].date);
            if (cmp == 0) cmp = str_casecmp_local(key.text, items[j].text);
            if (cmp >= 0) break;
            items[j + 1] = items[j];
            j--;
        }
        items[j + 1] = key;
    }
}


static void journal_show(const journal_item_t *items, int count, const char *prefix) {
    int shown = 0;
    for (int i = count - 1; i >= 0; i--) {
        if (prefix && *prefix && strncmp(items[i].date, prefix, strlen(prefix)) != 0) continue;
        char out[160];
        snprintf(out, sizeof out, "%2d. %.10s  %.96s", i + 1, items[i].date, items[i].text);
        print_line(out);
        shown++;
    }
    if (shown == 0) print_line("journal: no matching entries");
}

void app_journal(const char *arg) {
    journal_item_t *items = g_organizer_store.journal;
    char cmd[APP_TOKEN_MAX];
    char tok[APP_TOKEN_MAX];
    char today[16];
    planner_today_string(today, sizeof today);
    const char *s = next_token(arg, cmd, sizeof cmd);
    int count = journal_load(items, JOURNAL_ITEMS_MAX);
    if (count < 0) return;
    journal_sort(items, count);

    if (!*cmd || ci_eq(cmd, "list") || ci_eq(cmd, "show")) {
        app_draw_header("Journal");
        journal_show(items, count, "");
        print_line("Usage: journal add [DATE] TEXT | today | month YYYY-MM | edit");
        return;
    }

    if (ci_eq(cmd, "today")) {
        journal_show(items, count, today);
        return;
    }

    if (ci_eq(cmd, "month")) {
        next_token(s, tok, sizeof tok);
        if (!*tok || strlen(tok) != 7 || tok[4] != '-') {
            print_line("usage: journal month YYYY-MM");
            return;
        }
        journal_show(items, count, tok);
        return;
    }

    if (ci_eq(cmd, "edit")) {
        app_edit(JOURNAL_FILE);
        return;
    }

    if (ci_eq(cmd, "add") || ci_eq(cmd, "note")) {
        char date[16];
        char maybe_date[16];
        const char *text = NULL;

        const char *after_first = next_token(s, maybe_date, sizeof maybe_date);
        if (planner_valid_date(maybe_date)) {
            copy_cstr(date, sizeof date, maybe_date);
            text = skip_ws(after_first);
        } else {
            copy_cstr(date, sizeof date, today);
            text = skip_ws(s);
        }

        if (!organizer_field(text, sizeof items[0].text, false) || !planner_valid_date(date)) {
            print_line("journal: invalid date or overlong text");
            return;
        }
        if (count >= JOURNAL_ITEMS_MAX) {
            print_line("journal: log is full");
            return;
        }

        char record[JOURNAL_TEXT_MAX_ENTRY];
        int rlen = snprintf(record, sizeof record, "%s|%s\n", date, text);
        if (rlen < 0 || rlen >= (int)sizeof record) {
            print_line("journal: entry too long");
            return;
        }
        char *original = (char *)g_app_io_buf;
        int size = productivity_read(JOURNAL_FILE, original, APP_READ_MAX + 1);
        if (size < 0) return;
        size_t pos = (size_t)size;
        bool newline = pos && original[pos - 1] != '\n';
        if (pos + (size_t)newline + (size_t)rlen > APP_READ_MAX) {
            print_line("journal: file capacity reached");
            return;
        }
        if (newline) original[pos++] = '\n';
        memcpy(original + pos, record, (size_t)rlen);
        if (sys_fwrite(JOURNAL_FILE, original, (uint32_t)(pos + (size_t)rlen)) < 0) {
            ui_error("journal", "could not write entry");
            return;
        }
        ui_ok("journal: entry added");
        return;
    }

    print_line("usage: journal [list|add|today|month|edit]");
}

void app_tasks_export(const char *arg) {
    (void)arg;
    todo_item_t *items = g_organizer_store.todos;
    int count = todo_load(items, TODO_ITEMS_MAX);
    if (count < 0) return;
    
    if (count == 0) {
        print_line("tasks-export: no tasks to export");
        return;
    }

    char *buf = (char *)g_app_io_buf;
    size_t pos = 0;
    
    /* CSV header */
    int wrote = snprintf(buf + pos, sizeof g_app_io_buf - pos, "Status,Task\n");
    if (wrote < 0 || (size_t)wrote >= sizeof g_app_io_buf - pos) {
        print_line("tasks-export: buffer too small");
        return;
    }
    pos += (size_t)wrote;

    /* CSV rows (escape quotes in text) */
    for (int i = 0; i < count; i++) {
        const char *status = items[i].done ? "Done" : "Open";
        const char *text = items[i].text;
        
        /* Simple CSV: wrap text in quotes and escape internal quotes */
        wrote = snprintf(buf + pos, sizeof g_app_io_buf - pos, "%s,\"", status);
        if (wrote < 0 || (size_t)wrote >= sizeof g_app_io_buf - pos) {
            print_line("tasks-export: buffer too small");
            return;
        }
        pos += (size_t)wrote;

        for (int j = 0; text[j]; j++) {
            size_t needed = text[j] == '"' ? 2u : 1u;
            if (pos + needed + 2u > APP_READ_MAX) {
                print_line("tasks-export: buffer too small");
                return;
            }
            if (text[j] == '"') {
                buf[pos++] = '"';
                buf[pos++] = '"';
            } else {
                buf[pos++] = text[j];
            }
        }
        buf[pos++] = '"';
        buf[pos++] = '\n';
    }

    if (sys_fwrite("/TASKS-EXPORT.CSV", buf, (uint32_t)pos) < 0) {
        print_line("tasks-export: write failed");
        return;
    }
    
    char msg[96];
    snprintf(msg, sizeof msg, "tasks-export: exported %d task(s) to /TASKS-EXPORT.CSV", count);
    print_line(msg);
}

void app_journal_export(const char *arg) {
    (void)arg;
    journal_item_t *items = g_organizer_store.journal;
    int count = journal_load(items, JOURNAL_ITEMS_MAX);
    if (count < 0) return;
    
    if (count == 0) {
        print_line("journal-export: no entries to export");
        return;
    }
    
    /* Sort by date (newest first for markdown) */
    journal_sort(items, count);

    char *buf = (char *)g_app_io_buf;
    size_t pos = 0;
    
    /* Markdown header */
    int wrote = snprintf(buf + pos, sizeof g_app_io_buf - pos, "# Journal Export\n\n");
    if (wrote < 0 || (size_t)wrote >= sizeof g_app_io_buf - pos) {
        print_line("journal-export: buffer too small");
        return;
    }
    pos += (size_t)wrote;

    /* Markdown entries (newest first) */
    for (int i = count - 1; i >= 0; i--) {
        wrote = snprintf(buf + pos, sizeof g_app_io_buf - pos, "## %s\n\n%s\n\n",
                        items[i].date, items[i].text);
        if (wrote < 0 || (size_t)wrote >= sizeof g_app_io_buf - pos) {
            print_line("journal-export: buffer too small");
            return;
        }
        pos += (size_t)wrote;
    }

    if (sys_fwrite("/JOURNAL-EXPORT.MD", buf, (uint32_t)pos) < 0) {
        print_line("journal-export: write failed");
        return;
    }
    
    char msg[96];
    snprintf(msg, sizeof msg, "journal-export: exported %d entries to /JOURNAL-EXPORT.MD", count);
    print_line(msg);
}

void app_habits_export(const char *arg) {
    (void)arg;
    habit_item_t *items = g_organizer_store.habits;
    int count = habits_load(items, HABITS_MAX);
    if (count < 0) return;
    
    if (count == 0) {
        print_line("habits-export: no habits to export");
        return;
    }

    char *buf = (char *)g_app_io_buf;
    size_t pos = 0;
    
    /* CSV header */
    int wrote = snprintf(buf + pos, sizeof g_app_io_buf - pos, "Habit,Count,LastDate,Streak,BestStreak\n");
    if (wrote < 0 || (size_t)wrote >= sizeof g_app_io_buf - pos) {
        print_line("habits-export: buffer too small");
        return;
    }
    pos += (size_t)wrote;

    /* CSV rows */
    for (int i = 0; i < count; i++) {
        wrote = snprintf(buf + pos, sizeof g_app_io_buf - pos, "\"%s\",%d,%s,%d,%d\n",
                        items[i].name, items[i].count, items[i].last_date,
                        items[i].streak, items[i].best_streak);
        if (wrote < 0 || (size_t)wrote >= sizeof g_app_io_buf - pos) {
            print_line("habits-export: buffer too small");
            return;
        }
        pos += (size_t)wrote;
    }

    if (sys_fwrite("/HABITS-EXPORT.CSV", buf, (uint32_t)pos) < 0) {
        print_line("habits-export: write failed");
        return;
    }
    
    char msg[96];
    snprintf(msg, sizeof msg, "habits-export: exported %d habit(s) to /HABITS-EXPORT.CSV", count);
    print_line(msg);
}

static int habits_load(habit_item_t *items, int max_items) {
    char *buf = (char *)g_app_io_buf;
    int n = productivity_read(HABITS_FILE, buf, APP_READ_MAX + 1);
    if (n < 0) return n;
    return productivity_parsed(org_habits_parse(buf, (size_t)n, items, max_items), HABITS_FILE);
}

static bool habits_save(habit_item_t *items, int count) {
    int written = org_habits_write(items, count, (char *)g_app_io_buf, APP_READ_MAX + 1);
    return productivity_save(HABITS_FILE, written, "habits");
}

static int habits_find(const habit_item_t *items, int count, const char *key) {
    if (!key || !*key) return -1;
    for (int i = 0; i < count; i++) {
        if (str_casecmp_local(items[i].name, key) == 0) return i;
    }
    return -1;
}

static void habits_show(const habit_item_t *items, int count) {
    if (count == 0) {
        print_line("habits: no habits defined");
        return;
    }
    for (int i = 0; i < count; i++) {
        char out[160];
        snprintf(out, sizeof out, "%2d. %-16.16s cnt=%d stk=%d best=%d last=%.10s",
                 i + 1, items[i].name, items[i].count,
                 items[i].streak, items[i].best_streak,
                 *items[i].last_date ? items[i].last_date : "never");
        print_line(out);
    }
}

void app_habits(const char *arg) {
    habit_item_t *items = g_organizer_store.habits;
    char cmd[APP_TOKEN_MAX];
    char tok[APP_TOKEN_MAX];
    char today[16];
    planner_today_string(today, sizeof today);
    const char *s = next_token(arg, cmd, sizeof cmd);
    int count = habits_load(items, HABITS_MAX);
    if (count < 0) return;

    if (!*cmd || ci_eq(cmd, "list") || ci_eq(cmd, "show")) {
        habits_show(items, count);
        print_line("Usage: habits add NAME | done N|NAME [DATE] | reset N|NAME | edit");
        return;
    }

    if (ci_eq(cmd, "edit")) {
        app_edit(HABITS_FILE);
        return;
    }

    if (ci_eq(cmd, "add")) {
        const char *name = skip_ws(s);
        if (!organizer_field(name, sizeof items[0].name, true) || name[0] == '#') {
            print_line("habits: invalid or overlong name");
            return;
        }
        if (count >= HABITS_MAX) {
            print_line("habits: list is full");
            return;
        }
        if (habits_find(items, count, name) >= 0) {
            print_line("habits: already exists");
            return;
        }
        copy_cstr(items[count].name, sizeof items[count].name, name);
        items[count].count = 0;
        items[count].last_date[0] = '\0';
        items[count].streak = 0;
        items[count].best_streak = 0;
        if (habits_save(items, count + 1)) print_line("habits: added");
        return;
    }

    if (ci_eq(cmd, "done") || ci_eq(cmd, "check") || ci_eq(cmd, "mark")) {
        char when[16];
        const char *rest = next_token(s, tok, sizeof tok);
        next_token(rest, when, sizeof when);
        if (!*tok) {
            print_line("usage: habits done N|NAME [DATE]");
            return;
        }
        int idx = organizer_index(tok, count);
        if (idx < 0 || idx >= count) idx = habits_find(items, count, tok);
        if (idx < 0 || idx >= count) {
            print_line("habits: entry not found");
            return;
        }
        const char *date = *when ? when : today;
        if (!*when && !sys_rtc_is_set()) {
            print_line("habits: set the clock or supply a date");
            return;
        }
        int result = organizer_complete(items[idx].last_date, date,
                                        &items[idx].count, &items[idx].streak,
                                        &items[idx].best_streak);
        if (result < 0) {
            print_line("habits: invalid date, earlier date, or counter limit");
            return;
        }
        if (result == 0) {
            print_line("habits: already completed today");
            return;
        }
        copy_cstr(items[idx].last_date, sizeof items[idx].last_date, date);
        if (habits_save(items, count)) print_line("habits: completion recorded");
        return;
    }

    if (ci_eq(cmd, "reset") || ci_eq(cmd, "clear")) {
        next_token(s, tok, sizeof tok);
        if (!*tok) {
            print_line("usage: habits reset N|NAME");
            return;
        }
        int idx = organizer_index(tok, count);
        if (idx < 0 || idx >= count) idx = habits_find(items, count, tok);
        if (idx < 0 || idx >= count) {
            print_line("habits: entry not found");
            return;
        }
        items[idx].count = 0;
        items[idx].last_date[0] = '\0';
        items[idx].streak = 0;
        items[idx].best_streak = 0;
        if (habits_save(items, count)) print_line("habits: reset");
        return;
    }

    print_line("usage: habits [list|add|done|reset|edit]");
}

static void organizer_dashboard(const char *today) {
    char out[128];
    print_line("Organizer dashboard");
    snprintf(out, sizeof out, "Date: %s", today);
    print_line(out);

    int count = todo_load(g_organizer_store.todos, TODO_ITEMS_MAX);
    if (count < 0) {
        print_line("Tasks: unavailable");
    } else {
        int open = 0;
        int next = -1;
        for (int i = 0; i < count; i++) {
            if (g_organizer_store.todos[i].done) continue;
            open++;
            if (next < 0) next = i;
        }
        snprintf(out, sizeof out, "Tasks: %d open of %d", open, count);
        print_line(out);
        if (next >= 0) {
            snprintf(out, sizeof out, "  next: %.72s", g_organizer_store.todos[next].text);
            print_line(out);
        }
    }

    count = planner_load(g_organizer_store.planner, PLANNER_ITEMS_MAX);
    if (count < 0) {
        print_line("Planner: unavailable");
    } else {
        planner_sort(g_organizer_store.planner, count);
        int due = 0;
        for (int i = 0; i < count; i++) {
            if (strcmp(g_organizer_store.planner[i].date, today) == 0) due++;
        }
        snprintf(out, sizeof out, "Planner: %d entries, %d today", count, due);
        print_line(out);
        int shown = 0;
        for (int i = 0; i < count && shown < 2; i++) {
            if (strcmp(g_organizer_store.planner[i].date, today) != 0) continue;
            snprintf(out, sizeof out, "  %.72s", g_organizer_store.planner[i].text);
            print_line(out);
            shown++;
        }
    }

    count = journal_load(g_organizer_store.journal, JOURNAL_ITEMS_MAX);
    if (count < 0) {
        print_line("Journal: unavailable");
    } else {
        journal_sort(g_organizer_store.journal, count);
        int today_entries = 0;
        for (int i = 0; i < count; i++) {
            if (strcmp(g_organizer_store.journal[i].date, today) == 0) today_entries++;
        }
        snprintf(out, sizeof out, "Journal: %d entries, %d today", count, today_entries);
        print_line(out);
        if (count > 0) {
            snprintf(out, sizeof out, "  latest: %.10s  %.60s",
                     g_organizer_store.journal[count - 1].date,
                     g_organizer_store.journal[count - 1].text);
            print_line(out);
        }
    }

    count = habits_load(g_organizer_store.habits, HABITS_MAX);
    if (count < 0) {
        print_line("Habits: unavailable");
    } else {
        int done_today = 0;
        for (int i = 0; i < count; i++) {
            if (strcmp(g_organizer_store.habits[i].last_date, today) == 0) done_today++;
        }
        snprintf(out, sizeof out, "Habits: %d tracked, %d done today", count, done_today);
        print_line(out);
    }

    count = bookmarks_load(g_organizer_store.bookmarks, BOOKMARKS_MAX);
    if (count < 0) {
        print_line("Bookmarks: unavailable");
    } else {
        snprintf(out, sizeof out, "Bookmarks: %d saved", count);
        print_line(out);
    }
}

void app_organizer(const char *arg) {
    char today[16];
    planner_today_string(today, sizeof today);
    const char *cmd = skip_ws(arg);

    if (*cmd) {
        if (ci_eq(cmd, "tasks") || ci_eq(cmd, "todo")) app_todo("");
        else if (ci_eq(cmd, "planner") || ci_eq(cmd, "agenda")) app_planner("");
        else if (ci_eq(cmd, "journal") || ci_eq(cmd, "diary")) app_journal("");
        else if (ci_eq(cmd, "habits") || ci_eq(cmd, "habit")) app_habits("");
        else if (ci_eq(cmd, "bookmarks") || ci_eq(cmd, "bookmark")) app_bookmarks("");
        else if (ci_eq(cmd, "notes") || ci_eq(cmd, "memo")) app_notes("");
        else print_line("usage: organizer [tasks|planner|journal|habits|bookmarks|notes]");
        return;
    }

    while (1) {
        organizer_dashboard(today);
        print_line("n notes  t tasks  p planner  j journal  u habits  m bookmarks  q quit");
        int ch = sys_getchar();
        if (ch == 'q' || ch == 'Q' || ch == 0x03) break;
        if (ch == 'n' || ch == 'N') app_notes("");
        else if (ch == 't' || ch == 'T') app_todo("");
        else if (ch == 'p' || ch == 'P') app_planner("");
        else if (ch == 'j' || ch == 'J') app_journal("");
        else if (ch == 'u' || ch == 'U') app_habits("");
        else if (ch == 'm' || ch == 'M') app_bookmarks("");
        else print_line("organizer: unknown choice");
        print_line("");
    }
}
