/*
 * core/organizer.c — bounded parsing and serialization for the legacy
 * organizer files. See organizer.h for the accepted formats.
 */
#include "core/organizer.h"

#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const char *data;
    size_t len;
} slice_t;

static char _comments[ORG_COMMENT_MAX][ORG_COMMENT_LEN];
static int _comment_before[ORG_COMMENT_MAX];
static int _comment_count;
static bool _comment_overflow;

static void comments_reset(void) {
    _comment_count = 0;
    _comment_overflow = false;
}

static void comment_keep(const char *text, size_t len, int before) {
    if (_comment_overflow) return;
    if (_comment_count >= ORG_COMMENT_MAX || len + 2 > ORG_COMMENT_LEN) {
        _comment_overflow = true;
        return;
    }
    memcpy(_comments[_comment_count], text, len);
    _comments[_comment_count][len] = '\0';
    _comment_before[_comment_count] = before;
    _comment_count++;
}

static bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static slice_t slice_trim(slice_t s) {
    while (s.len > 0 && is_space(s.data[s.len - 1]))
        s.len--;
    while (s.len > 0 && (s.data[0] == ' ' || s.data[0] == '\t')) {
        s.data++;
        s.len--;
    }
    return s;
}

static bool next_line(const char **cursor, const char *end, slice_t *line) {
    if (*cursor >= end) return false;
    const char *nl = (const char *)memchr(*cursor, '\n', (size_t)(end - *cursor));
    const char *stop = nl ? nl : end;
    line->data = *cursor;
    line->len = (size_t)(stop - *cursor);
    *cursor = nl ? nl + 1 : end;
    return true;
}

static bool starts_with(slice_t s, const char *prefix) {
    size_t n = strlen(prefix);
    return s.len >= n && memcmp(s.data, prefix, n) == 0;
}

static bool parse_uint(slice_t s, int *out) {
    s = slice_trim(s);
    if (s.len == 0) return false;
    int value = 0;
    for (size_t i = 0; i < s.len; i++) {
        if (s.data[i] < '0' || s.data[i] > '9') return false;
        int digit = s.data[i] - '0';
        if (value > (INT_MAX - digit) / 10) return false;
        value = value * 10 + digit;
    }
    *out = value;
    return true;
}

static bool copy_field(char *dst, size_t dst_cap, slice_t s) {
    if (s.len >= dst_cap) return false;
    if (s.len > 0) memcpy(dst, s.data, s.len);
    dst[s.len] = '\0';
    return true;
}

static bool input_valid(const char *text, size_t len) {
    if (len == 0) return true;
    if (!text) return false;
    return memchr(text, '\0', len) == NULL;
}

static bool open_parse(const char *text, size_t len, const void *items, int max_items) {
    comments_reset();
    if (max_items < 0 || (max_items > 0 && !items)) return false;
    return input_valid(text, len);
}

static bool put(char *out, size_t cap, size_t *pos, const char *fmt, ...) {
    if (*pos >= cap) return false;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out + *pos, cap - *pos, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap - *pos) return false;
    *pos += (size_t)n;
    return true;
}

static bool put_comments(char *out, size_t cap, size_t *pos, int before) {
    for (int i = 0; i < _comment_count; i++) {
        if (_comment_before[i] != before) continue;
        if (!put(out, cap, pos, "%s\n", _comments[i])) return false;
    }
    return true;
}

static bool put_trailing_comments(char *out, size_t cap, size_t *pos, int count) {
    for (int i = 0; i < _comment_count; i++) {
        if (_comment_before[i] < count) continue;
        if (!put(out, cap, pos, "%s\n", _comments[i])) return false;
    }
    return true;
}

static int write_begin(const void *items, int count) {
    if (count < 0 || (count > 0 && !items)) return ORG_ERR_INVALID;
    if (_comment_overflow) return ORG_ERR_COMMENTS;
    return 0;
}

int org_todo_parse(const char *text, size_t len, org_todo_t *items, int max_items) {
    if (!open_parse(text, len, items, max_items)) return ORG_ERR_INVALID;

    int count = 0;
    slice_t line;
    const char *cursor = text ? text : "";
    const char *end = cursor + len;
    while (next_line(&cursor, end, &line)) {
        slice_t s = slice_trim(line);
        if (s.len == 0) continue;
        if (count >= max_items) return ORG_ERR_TOO_MANY;

        bool done = false;
        if (starts_with(s, "[x]") || starts_with(s, "[X]")) {
            done = true;
            s.data += 3;
            s.len -= 3;
        } else if (starts_with(s, "[ ]")) {
            s.data += 3;
            s.len -= 3;
        }
        s = slice_trim(s);
        if (s.len == 0) return ORG_ERR_INVALID;
        if (s.len >= ORG_TODO_TEXT_MAX) return ORG_ERR_TOO_LONG;

        items[count].done = done;
        copy_field(items[count].text, sizeof items[count].text, s);
        count++;
    }
    return count;
}

int org_todo_write(const org_todo_t *items, int count, char *out, size_t out_cap) {
    int rc = write_begin(items, count);
    if (rc < 0) return rc;
    if (!out || out_cap == 0) return ORG_ERR_SPACE;

    size_t pos = 0;
    for (int i = 0; i < count; i++) {
        if (!put_comments(out, out_cap, &pos, i)) return ORG_ERR_SPACE;
        if (!put(out, out_cap, &pos, "[%c] %s\n", items[i].done ? 'x' : ' ', items[i].text))
            return ORG_ERR_SPACE;
    }
    if (!put_trailing_comments(out, out_cap, &pos, count)) return ORG_ERR_SPACE;
    return (int)pos;
}

static int parse_dated(const char *text, size_t len, org_dated_t *items, int max_items) {
    if (!open_parse(text, len, items, max_items)) return ORG_ERR_INVALID;

    int count = 0;
    slice_t line;
    const char *cursor = text ? text : "";
    const char *end = cursor + len;
    while (next_line(&cursor, end, &line)) {
        slice_t s = slice_trim(line);
        if (s.len == 0) continue;
        if (s.data[0] == '#') {
            comment_keep(s.data, s.len, count);
            continue;
        }
        if (count >= max_items) return ORG_ERR_TOO_MANY;

        const char *bar = (const char *)memchr(s.data, '|', s.len);
        if (!bar) return ORG_ERR_INVALID;
        slice_t date = {s.data, (size_t)(bar - s.data)};
        slice_t body = {bar + 1, s.len - (size_t)(bar - s.data) - 1};
        date = slice_trim(date);
        body = slice_trim(body);

        char date_text[ORG_DATE_MAX];
        if (!copy_field(date_text, sizeof date_text, date) || !organizer_date(date_text, NULL))
            return ORG_ERR_INVALID;
        if (body.len == 0) return ORG_ERR_INVALID;
        if (body.len >= ORG_TODO_TEXT_MAX) return ORG_ERR_TOO_LONG;

        memcpy(items[count].date, date_text, strlen(date_text) + 1);
        copy_field(items[count].text, sizeof items[count].text, body);
        count++;
    }
    return count;
}

static int write_dated(const org_dated_t *items, int count, char *out, size_t out_cap) {
    int rc = write_begin(items, count);
    if (rc < 0) return rc;
    if (!out || out_cap == 0) return ORG_ERR_SPACE;

    size_t pos = 0;
    for (int i = 0; i < count; i++) {
        if (!put_comments(out, out_cap, &pos, i)) return ORG_ERR_SPACE;
        if (!put(out, out_cap, &pos, "%s|%s\n", items[i].date, items[i].text)) return ORG_ERR_SPACE;
    }
    if (!put_trailing_comments(out, out_cap, &pos, count)) return ORG_ERR_SPACE;
    return (int)pos;
}

int org_planner_parse(const char *text, size_t len, org_planner_t *items, int max_items) {
    return parse_dated(text, len, items, max_items);
}

int org_planner_write(const org_planner_t *items, int count, char *out, size_t out_cap) {
    return write_dated(items, count, out, out_cap);
}

int org_journal_parse(const char *text, size_t len, org_journal_t *items, int max_items) {
    return parse_dated(text, len, items, max_items);
}

int org_journal_write(const org_journal_t *items, int count, char *out, size_t out_cap) {
    return write_dated(items, count, out, out_cap);
}

int org_bookmarks_parse(const char *text, size_t len, org_bookmark_t *items, int max_items) {
    if (!open_parse(text, len, items, max_items)) return ORG_ERR_INVALID;

    int count = 0;
    slice_t line;
    const char *cursor = text ? text : "";
    const char *end = cursor + len;
    while (next_line(&cursor, end, &line)) {
        slice_t s = slice_trim(line);
        if (s.len == 0) continue;
        if (s.data[0] == '#') {
            comment_keep(s.data, s.len, count);
            continue;
        }
        if (count >= max_items) return ORG_ERR_TOO_MANY;

        const char *bar = (const char *)memchr(s.data, '|', s.len);
        if (!bar) return ORG_ERR_INVALID;
        slice_t label = {s.data, (size_t)(bar - s.data)};
        slice_t rest = {bar + 1, s.len - (size_t)(bar - s.data) - 1};
        label = slice_trim(label);

        slice_t target = rest;
        slice_t cwd = {NULL, 0};
        const char *bar2 = (const char *)memchr(rest.data, '|', rest.len);
        if (bar2) {
            target.len = (size_t)(bar2 - rest.data);
            cwd.data = bar2 + 1;
            cwd.len = rest.len - target.len - 1;
        }
        target = slice_trim(target);
        cwd = slice_trim(cwd);

        if (label.len == 0 || target.len == 0) return ORG_ERR_INVALID;
        if (label.len >= ORG_BOOKMARK_LABEL_MAX) return ORG_ERR_TOO_LONG;
        if (target.len >= ORG_TOKEN_MAX || cwd.len >= ORG_TOKEN_MAX) return ORG_ERR_TOO_LONG;

        copy_field(items[count].label, sizeof items[count].label, label);
        copy_field(items[count].target, sizeof items[count].target, target);
        copy_field(items[count].cwd, sizeof items[count].cwd, cwd);
        count++;
    }
    return count;
}

int org_bookmarks_write(const org_bookmark_t *items, int count, char *out, size_t out_cap) {
    int rc = write_begin(items, count);
    if (rc < 0) return rc;
    if (!out || out_cap == 0) return ORG_ERR_SPACE;

    size_t pos = 0;
    for (int i = 0; i < count; i++) {
        if (!put_comments(out, out_cap, &pos, i)) return ORG_ERR_SPACE;
        bool ok = *items[i].cwd
                      ? put(out, out_cap, &pos, "%s|%s|%s\n", items[i].label, items[i].target,
                            items[i].cwd)
                      : put(out, out_cap, &pos, "%s|%s\n", items[i].label, items[i].target);
        if (!ok) return ORG_ERR_SPACE;
    }
    if (!put_trailing_comments(out, out_cap, &pos, count)) return ORG_ERR_SPACE;
    return (int)pos;
}

int org_habits_parse(const char *text, size_t len, org_habit_t *items, int max_items) {
    if (!open_parse(text, len, items, max_items)) return ORG_ERR_INVALID;

    int count = 0;
    slice_t line;
    const char *cursor = text ? text : "";
    const char *end = cursor + len;
    while (next_line(&cursor, end, &line)) {
        slice_t s = slice_trim(line);
        if (s.len == 0) continue;
        if (s.data[0] == '#') {
            comment_keep(s.data, s.len, count);
            continue;
        }
        if (count >= max_items) return ORG_ERR_TOO_MANY;

        const char *bar1 = (const char *)memchr(s.data, '|', s.len);
        if (!bar1) return ORG_ERR_INVALID;
        slice_t name = {s.data, (size_t)(bar1 - s.data)};
        slice_t rest = {bar1 + 1, s.len - (size_t)(bar1 - s.data) - 1};
        name = slice_trim(name);

        const char *bar2 = (const char *)memchr(rest.data, '|', rest.len);
        if (!bar2) return ORG_ERR_INVALID;
        slice_t count_field = {rest.data, (size_t)(bar2 - rest.data)};
        slice_t tail = {bar2 + 1, rest.len - (size_t)(bar2 - rest.data) - 1};

        slice_t last = tail;
        slice_t streak_field = {NULL, 0};
        slice_t best_field = {NULL, 0};
        const char *bar3 = (const char *)memchr(tail.data, '|', tail.len);
        if (bar3) {
            last.len = (size_t)(bar3 - tail.data);
            slice_t extra = {bar3 + 1, tail.len - last.len - 1};
            const char *bar4 = (const char *)memchr(extra.data, '|', extra.len);
            if (bar4) {
                streak_field.data = extra.data;
                streak_field.len = (size_t)(bar4 - extra.data);
                best_field.data = bar4 + 1;
                best_field.len = extra.len - streak_field.len - 1;
                if (memchr(best_field.data, '|', best_field.len)) return ORG_ERR_INVALID;
            } else {
                streak_field = extra;
            }
        }
        last = slice_trim(last);
        streak_field = slice_trim(streak_field);
        best_field = slice_trim(best_field);

        if (name.len == 0) return ORG_ERR_INVALID;
        if (name.len >= ORG_HABIT_NAME_MAX || last.len >= ORG_DATE_MAX) return ORG_ERR_TOO_LONG;

        char last_text[ORG_DATE_MAX];
        if (!copy_field(last_text, sizeof last_text, last)) return ORG_ERR_TOO_LONG;
        if (*last_text && strcmp(last_text, "none") != 0 && !organizer_date(last_text, NULL))
            return ORG_ERR_INVALID;

        int parsed_count = 0;
        int parsed_streak = 0;
        int parsed_best = 0;
        if (!parse_uint(count_field, &parsed_count)) return ORG_ERR_NUMERIC;
        if (streak_field.data && !parse_uint(streak_field, &parsed_streak)) return ORG_ERR_NUMERIC;
        if (best_field.data && !parse_uint(best_field, &parsed_best)) return ORG_ERR_NUMERIC;
        if (!best_field.data) parsed_best = parsed_streak;
        if (parsed_best < parsed_streak) return ORG_ERR_NUMERIC;

        copy_field(items[count].name, sizeof items[count].name, name);
        copy_field(items[count].last_date, sizeof items[count].last_date, last);
        items[count].count = parsed_count;
        items[count].streak = parsed_streak;
        items[count].best_streak = parsed_best;
        count++;
    }
    return count;
}

int org_habits_write(const org_habit_t *items, int count, char *out, size_t out_cap) {
    int rc = write_begin(items, count);
    if (rc < 0) return rc;
    if (!out || out_cap == 0) return ORG_ERR_SPACE;

    size_t pos = 0;
    for (int i = 0; i < count; i++) {
        if (!put_comments(out, out_cap, &pos, i)) return ORG_ERR_SPACE;
        if (!put(out, out_cap, &pos, "%s|%d|%s|%d|%d\n", items[i].name, items[i].count,
                 *items[i].last_date ? items[i].last_date : "none", items[i].streak,
                 items[i].best_streak))
            return ORG_ERR_SPACE;
    }
    if (!put_trailing_comments(out, out_cap, &pos, count)) return ORG_ERR_SPACE;
    return (int)pos;
}
