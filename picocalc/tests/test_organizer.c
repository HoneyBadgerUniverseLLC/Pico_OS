#include "core/organizer.h"
#include "test_util.h"

void test_organizer(void) {
    int n = -1;
    CHECK(organizer_uint("0", &n));
    CHECK_EQ(n, 0);
    CHECK(organizer_uint("2147483647", &n));
    CHECK_EQ(n, INT_MAX);
    CHECK(!organizer_uint("2147483648", &n));
    CHECK(!organizer_uint("12junk", &n));
    CHECK(!organizer_uint("-1", &n));
    CHECK(!organizer_uint("", &n));
    CHECK_EQ(organizer_index("2", 3), 1);
    CHECK_EQ(organizer_index("2abc", 3), -1);
    CHECK_EQ(organizer_index("0", 3), -1);
    CHECK_EQ(organizer_index("4", 3), -1);
    CHECK(organizer_field("abc", 4, true));
    CHECK(!organizer_field("abcd", 4, true));
    CHECK(!organizer_field("a|b", 8, true));
    CHECK(organizer_field("a|b", 8, false));
    CHECK(!organizer_field("a\nb", 8, false));
    CHECK(organizer_date("2024-02-29", NULL));
    CHECK(!organizer_date("2026-02-29", NULL));
    CHECK(!organizer_date("1900-02-29", NULL));
    CHECK(organizer_date("2000-02-29", NULL));
    CHECK(!organizer_date("2026-04-31", NULL));
    CHECK(!organizer_date("0000-01-01", NULL));
    CHECK(!organizer_date("2026-13-01", NULL));
    int count = 0, streak = 0, best = 0;
    CHECK_EQ(organizer_complete("none", "2024-02-28", &count, &streak, &best), 1);
    CHECK_EQ(count, 1);
    CHECK_EQ(streak, 1);
    CHECK_EQ(organizer_complete("2024-02-28", "2024-02-28", &count, &streak, &best), 0);
    CHECK_EQ(count, 1);
    CHECK_EQ(organizer_complete("2024-02-28", "2024-02-29", &count, &streak, &best), 1);
    CHECK_EQ(streak, 2);
    CHECK_EQ(organizer_complete("2024-02-29", "2024-03-01", &count, &streak, &best), 1);
    CHECK_EQ(streak, 3);
    CHECK_EQ(best, 3);
    CHECK_EQ(organizer_complete("2024-03-01", "2024-02-29", &count, &streak, &best), -1);
    CHECK_EQ(count, 3);
    CHECK_EQ(organizer_complete("2024-03-28", "2024-04-01", &count, &streak, &best), 1);
    CHECK_EQ(streak, 1);
    CHECK_EQ(best, 3);
    CHECK_EQ(organizer_complete("2024-12-31", "2025-01-01", &count, &streak, &best), 1);
    CHECK_EQ(streak, 2);
    count = INT_MAX;
    CHECK_EQ(organizer_complete("2025-01-01", "2025-01-02", &count, &streak, &best), -1);
    CHECK_EQ(count, INT_MAX);

    /* Todo parser and serializer. */
    org_todo_t todos[4];
    const char *todo_doc = "  [ ] first  \n[x] second\nplain\r\n\n";
    CHECK_EQ(org_todo_parse(todo_doc, strlen(todo_doc), todos, 4), 3);
    CHECK(!todos[0].done);
    CHECK_STR_EQ(todos[0].text, "first");
    CHECK(todos[1].done);
    CHECK_STR_EQ(todos[1].text, "second");
    CHECK(!todos[2].done);
    CHECK_STR_EQ(todos[2].text, "plain");
    CHECK_EQ(org_todo_parse(NULL, 0, todos, 4), 0);
    CHECK_EQ(org_todo_parse("[ ]\n", strlen("[ ]\n"), todos, 4), ORG_ERR_INVALID);
    CHECK_EQ(org_todo_parse("a\0b", 3, todos, 4), ORG_ERR_INVALID);
    CHECK_EQ(org_todo_parse("x\nx\nx\n", strlen("x\nx\nx\n"), todos, 2), ORG_ERR_TOO_MANY);
    char long_text[ORG_TODO_TEXT_MAX + 2];
    memset(long_text, 'a', sizeof long_text - 2);
    long_text[sizeof long_text - 2] = '\n';
    long_text[sizeof long_text - 1] = '\0';
    CHECK_EQ(org_todo_parse(long_text, sizeof long_text - 1, todos, 4), ORG_ERR_TOO_LONG);
    char todo_out[64];
    int written = org_todo_parse(todo_doc, strlen(todo_doc), todos, 4);
    CHECK_EQ(written, 3);
    written = org_todo_write(todos, 3, todo_out, sizeof todo_out);
    CHECK_EQ(written, 31);
    CHECK_STR_EQ(todo_out, "[ ] first\n[x] second\n[ ] plain\n");
    CHECK_EQ(org_todo_write(todos, 3, todo_out, 8), ORG_ERR_SPACE);
    CHECK_EQ(org_todo_write(NULL, 1, todo_out, sizeof todo_out), ORG_ERR_INVALID);

    /* Planner parser: validation, limits and comment round-trip. */
    org_planner_t planner[4];
    const char *planner_doc = "# agenda\n2024-05-02|b\n2024-05-01|a\n# tail\n";
    char planner_copy[sizeof "# agenda\n2024-05-02|b\n2024-05-01|a\n# tail\n"];
    memcpy(planner_copy, planner_doc, sizeof planner_copy);
    CHECK_EQ(org_planner_parse(planner_doc, strlen(planner_doc), planner, 4), 2);
    CHECK(memcmp(planner_copy, planner_doc, sizeof planner_copy) == 0);
    CHECK_STR_EQ(planner[0].date, "2024-05-02");
    CHECK_STR_EQ(planner[0].text, "b");
    char planner_out[128];
    written = org_planner_write(planner, 2, planner_out, sizeof planner_out);
    CHECK_EQ(written, (int)strlen(planner_out));
    CHECK_STR_EQ(planner_out, "# agenda\n2024-05-02|b\n2024-05-01|a\n# tail\n");
    CHECK_EQ(org_planner_parse("# only\n", strlen("# only\n"), planner, 4), 0);
    CHECK_EQ(org_planner_write(planner, 0, planner_out, sizeof planner_out), 7);
    CHECK_STR_EQ(planner_out, "# only\n");
    CHECK_EQ(org_planner_parse("2023-02-29|a\n", strlen("2023-02-29|a\n"), planner, 4),
             ORG_ERR_INVALID);
    CHECK_EQ(org_planner_parse("2024-01-01\n", strlen("2024-01-01\n"), planner, 4),
             ORG_ERR_INVALID);
    CHECK_EQ(org_planner_parse("2024-01-01|\n", strlen("2024-01-01|\n"), planner, 4),
             ORG_ERR_INVALID);
    CHECK_EQ(org_planner_parse("2024-05-02|b\n2024-05-01|a\n",
                               strlen("2024-05-02|b\n2024-05-01|a\n"), planner, 1),
             ORG_ERR_TOO_MANY);
    char planner_long[11 + ORG_TODO_TEXT_MAX + 2];
    memcpy(planner_long, "2024-05-02|", 11);
    memset(planner_long + 11, 'c', ORG_TODO_TEXT_MAX);
    planner_long[11 + ORG_TODO_TEXT_MAX] = '\n';
    planner_long[11 + ORG_TODO_TEXT_MAX + 1] = '\0';
    CHECK_EQ(org_planner_parse(planner_long, strlen(planner_long), planner, 4), ORG_ERR_TOO_LONG);

    /* Journal uses the same dated format. */
    org_journal_t journal[2];
    const char *journal_doc = "# journal\n2024-05-02|entry\n";
    CHECK_EQ(org_journal_parse(journal_doc, strlen(journal_doc), journal, 2), 1);
    CHECK_STR_EQ(journal[0].text, "entry");
    written = org_journal_write(journal, 1, planner_out, sizeof planner_out);
    CHECK_STR_EQ(planner_out, "# journal\n2024-05-02|entry\n");
    CHECK_EQ(written, (int)strlen(planner_out));

    /* Bookmarks: optional CWD, limits and comment round-trip. */
    org_bookmark_t bookmarks[3];
    const char *bookmark_doc = "# links\nhome|/home\nwork|/work|/src\n";
    CHECK_EQ(org_bookmarks_parse(bookmark_doc, strlen(bookmark_doc), bookmarks, 3), 2);
    CHECK_STR_EQ(bookmarks[0].label, "home");
    CHECK_STR_EQ(bookmarks[0].target, "/home");
    CHECK_STR_EQ(bookmarks[0].cwd, "");
    CHECK_STR_EQ(bookmarks[1].cwd, "/src");
    char bookmark_out[128];
    written = org_bookmarks_write(bookmarks, 2, bookmark_out, sizeof bookmark_out);
    CHECK_STR_EQ(bookmark_out, "# links\nhome|/home\nwork|/work|/src\n");
    CHECK_EQ(written, (int)strlen(bookmark_out));
    CHECK_EQ(org_bookmarks_parse("nopipe\n", strlen("nopipe\n"), bookmarks, 3), ORG_ERR_INVALID);
    CHECK_EQ(org_bookmarks_parse("|target\n", strlen("|target\n"), bookmarks, 3), ORG_ERR_INVALID);
    CHECK_EQ(org_bookmarks_parse("label|\n", strlen("label|\n"), bookmarks, 3), ORG_ERR_INVALID);
    char wide[ORG_TOKEN_MAX + 1];
    memset(wide, 'x', sizeof wide - 1);
    wide[sizeof wide - 1] = '\0';
    char bookmark_big[ORG_TOKEN_MAX + 8];
    snprintf(bookmark_big, sizeof bookmark_big, "label|%s\n", wide);
    CHECK_EQ(org_bookmarks_parse(bookmark_big, strlen(bookmark_big), bookmarks, 3),
             ORG_ERR_TOO_LONG);
    const char *label_big = "aaaaaaaaaaaaaaaaaaaaaaaa|target\n";
    CHECK_EQ(org_bookmarks_parse(label_big, strlen(label_big), bookmarks, 3), ORG_ERR_TOO_LONG);

    /* Habits: legacy field widths, strict numbers, comments and limits. */
    org_habit_t habits[4];
    const char *habit_doc = "# habits\nRun|3|2024-02-28\nWalk|1|none|2\nRead|0||0|0\n";
    CHECK_EQ(org_habits_parse(habit_doc, strlen(habit_doc), habits, 4), 3);
    CHECK_STR_EQ(habits[0].name, "Run");
    CHECK_EQ(habits[0].count, 3);
    CHECK_EQ(habits[0].streak, 0);
    CHECK_EQ(habits[0].best_streak, 0);
    CHECK_STR_EQ(habits[0].last_date, "2024-02-28");
    CHECK_STR_EQ(habits[1].last_date, "none");
    CHECK_EQ(habits[1].streak, 2);
    CHECK_EQ(habits[1].best_streak, 2);
    CHECK_EQ(habits[2].best_streak, 0);
    char habit_out[160];
    written = org_habits_write(habits, 3, habit_out, sizeof habit_out);
    CHECK_STR_EQ(habit_out, "# habits\nRun|3|2024-02-28|0|0\nWalk|1|none|2|2\nRead|0|none|0|0\n");
    CHECK_EQ(written, (int)strlen(habit_out));
    CHECK_EQ(org_habits_parse("Run|x|none\n", strlen("Run|x|none\n"), habits, 4), ORG_ERR_NUMERIC);
    CHECK_EQ(org_habits_parse("Run|-1|none\n", strlen("Run|-1|none\n"), habits, 4),
             ORG_ERR_NUMERIC);
    CHECK_EQ(org_habits_parse("Run|2147483648|none\n", strlen("Run|2147483648|none\n"), habits, 4),
             ORG_ERR_NUMERIC);
    CHECK_EQ(org_habits_parse("Run|1|garbage\n", strlen("Run|1|garbage\n"), habits, 4),
             ORG_ERR_INVALID);
    CHECK_EQ(org_habits_parse("Run|1|none|3|2\n", strlen("Run|1|none|3|2\n"), habits, 4),
             ORG_ERR_NUMERIC);
    CHECK_EQ(org_habits_parse("Run|1|none|1|1|9\n", strlen("Run|1|none|1|1|9\n"), habits, 4),
             ORG_ERR_INVALID);
    CHECK_EQ(org_habits_parse("Run|1\n", strlen("Run|1\n"), habits, 4), ORG_ERR_INVALID);
    CHECK_EQ(
        org_habits_parse("Run|1|1234567890123456\n", strlen("Run|1|1234567890123456\n"), habits, 4),
        ORG_ERR_TOO_LONG);
    CHECK_EQ(org_habits_parse("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa|1|none\n",
                              strlen("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa|1|none\n"), habits, 4),
             ORG_ERR_TOO_LONG);
    CHECK_EQ(org_habits_parse("A|1|none\nB|1|none\n", strlen("A|1|none\nB|1|none\n"), habits, 1),
             ORG_ERR_TOO_MANY);

    /* More comments than the preservation pool can hold refuse the rewrite. */
    char comment_doc[ORG_COMMENT_MAX * 8 + 1];
    size_t pos = 0;
    for (int i = 0; i < ORG_COMMENT_MAX + 1; i++)
        pos += (size_t)snprintf(comment_doc + pos, sizeof comment_doc - pos, "# c\n");
    CHECK_EQ(org_planner_parse(comment_doc, pos, planner, 4), 0);
    CHECK_EQ(org_planner_write(planner, 0, planner_out, sizeof planner_out), ORG_ERR_COMMENTS);
}
