#pragma once
#include <stdbool.h>
#include <limits.h>
#include <string.h>
#include "core/datetime.h"

/* Reject overflow and partial numeric input; do not use atoi for records. */
static inline bool organizer_uint(const char *s, int *out) {
    if (!s || !*s) return false;
    int n = 0;
    for (; *s; ++s) {
        if (*s < '0' || *s > '9') return false;
        int digit = *s - '0';
        if (n > (INT_MAX - digit) / 10) return false;
        n = n * 10 + digit;
    }
    *out = n;
    return true;
}

static inline bool organizer_date(const char *s, int64_t *epoch) {
    if (!s || strlen(s) != 10 || s[4] != '-' || s[7] != '-') return false;
    for (int i = 0; i < 10; ++i)
        if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) return false;
    int y = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + s[3] - '0';
    int m = (s[5] - '0') * 10 + s[6] - '0', d = (s[8] - '0') * 10 + s[9] - '0';
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (y < 1 || m < 1 || m > 12 || d < 1) return false;
    int limit = days[m - 1] + (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
    if (d > limit) return false;
    if (epoch) *epoch = datetime_ymd_to_epoch_ms(y, m, d, 0, 0, 0);
    return true;
}

/* 1=new completion, 0=already completed, -1=invalid/backdated/overflow.
   On failure and duplicates the supplied state is unchanged. */
static inline int organizer_complete(const char *last, const char *date, int *count, int *streak,
                                     int *best) {
    int64_t current, previous = 0;
    if (!organizer_date(date, &current) || *count < 0 || *streak < 0 || *best < *streak) return -1;
    bool known = *last && strcmp(last, "none") != 0;
    if (known && !organizer_date(last, &previous)) return -1;
    if (known && current == previous) return 0;
    if ((known && current < previous) || *count == INT_MAX) return -1;
    bool consecutive = known && current - previous == 86400000LL;
    if (consecutive && *streak == INT_MAX) return -1;
    int next = consecutive ? *streak + 1 : 1;
    ++*count;
    *streak = next;
    if (next > *best) *best = next;
    return 1;
}

static inline int organizer_index(const char *s, int count) {
    int n;
    return organizer_uint(s, &n) && n > 0 && n <= count ? n - 1 : -1;
}

static inline bool organizer_field(const char *s, size_t cap, bool delimited) {
    return s && *s && strlen(s) < cap && !strchr(s, '\r') && !strchr(s, '\n') &&
           (!delimited || !strchr(s, '|'));
}

/* ------------------------------------------------------------------ */
/* Host-testable document parsers                                      */
/*                                                                     */
/* Bounded parsers and serializers for the five organizer files. An    */
/* unreadable, malformed, oversized or excess record is refused so the */
/* caller can leave the original file untouched. Comment lines ('#')   */
/* are retained and re-emitted when a document is rewritten.           */
/* ------------------------------------------------------------------ */

#if defined(PICO_RP2350A) || defined(PICO_RP2350)
#define ORG_TOKEN_MAX 512
#else
#define ORG_TOKEN_MAX 256
#endif

enum {
    ORG_TODO_ITEMS_MAX = 64,
    ORG_TODO_TEXT_MAX = 96,
    ORG_PLANNER_ITEMS_MAX = 96,
    ORG_JOURNAL_ITEMS_MAX = 96,
    ORG_BOOKMARKS_MAX = 32,
    ORG_BOOKMARK_LABEL_MAX = 24,
    ORG_HABITS_MAX = 32,
    ORG_HABIT_NAME_MAX = 32,
    ORG_DATE_MAX = 16,
    ORG_COMMENT_MAX = 16,
    ORG_COMMENT_LEN = 96
};

/* Parsers return a record count or one of these negative codes. Writers
   return the output length or one of the write-related codes. */
enum {
    ORG_ERR_INVALID = -1,  /* malformed record */
    ORG_ERR_TOO_MANY = -2, /* more records than the caller can hold */
    ORG_ERR_TOO_LONG = -3, /* field longer than the legacy format allows */
    ORG_ERR_NUMERIC = -4,  /* non-numeric or out-of-range count/streak */
    ORG_ERR_COMMENTS = -5, /* comments exceed preservation capacity */
    ORG_ERR_SPACE = -6     /* output buffer is too small */
};

typedef struct {
    bool done;
    char text[ORG_TODO_TEXT_MAX];
} org_todo_t;

typedef struct {
    char date[ORG_DATE_MAX];
    char text[ORG_TODO_TEXT_MAX];
} org_dated_t;

typedef org_dated_t org_planner_t;
typedef org_dated_t org_journal_t;

typedef struct {
    char label[ORG_BOOKMARK_LABEL_MAX];
    char target[ORG_TOKEN_MAX];
    char cwd[ORG_TOKEN_MAX];
} org_bookmark_t;

typedef struct {
    char name[ORG_HABIT_NAME_MAX];
    int count;
    char last_date[ORG_DATE_MAX];
    int streak;
    int best_streak;
} org_habit_t;

/* Formats accepted: "[ ] text", "[x] text" or bare "text" per line. */
int org_todo_parse(const char *text, size_t len, org_todo_t *items, int max_items);
int org_todo_write(const org_todo_t *items, int count, char *out, size_t out_cap);

/* Formats accepted: "YYYY-MM-DD|text" per line. */
int org_planner_parse(const char *text, size_t len, org_planner_t *items, int max_items);
int org_planner_write(const org_planner_t *items, int count, char *out, size_t out_cap);

/* Same record format as the planner. */
int org_journal_parse(const char *text, size_t len, org_journal_t *items, int max_items);
int org_journal_write(const org_journal_t *items, int count, char *out, size_t out_cap);

/* Formats accepted: "label|target" or "label|target|cwd" per line. */
int org_bookmarks_parse(const char *text, size_t len, org_bookmark_t *items, int max_items);
int org_bookmarks_write(const org_bookmark_t *items, int count, char *out, size_t out_cap);

/* Formats accepted: "name|count|last" plus optional "|streak|best". */
int org_habits_parse(const char *text, size_t len, org_habit_t *items, int max_items);
int org_habits_write(const org_habit_t *items, int count, char *out, size_t out_cap);
