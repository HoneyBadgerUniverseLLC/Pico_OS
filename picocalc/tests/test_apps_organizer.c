/*
 * test_apps_organizer.c — end-to-end host coverage for the organizer
 * commands against the in-memory FAT card.
 */
#include "apps.h"
#include "apps/app_internal.h"
#include "core/organizer.h"
#include "fat.h"
#include "mock_apps.h"
#include "mock_lcd.h"
#include "test_sd.h"
#include "test_util.h"

#include <stdint.h>
#include <string.h>

static void reset_card(void) {
    test_sd_format();
    CHECK_EQ(fat_mount(), FAT_OK);
    mock_apps_reset();
}

static bool put_file(const char *path, const char *text) {
    return fat_create(path, (const uint8_t *)text, (uint32_t)strlen(text)) == FAT_OK;
}

static bool get_file(const char *path, char *out, size_t cap) {
    fat_file_t file;
    if (fat_open(path, &file) != FAT_OK) {
        out[0] = '\0';
        return false;
    }
    if (file.size >= cap) return false;
    int32_t n = fat_read(&file, out, file.size);
    if (n < 0 || (uint32_t)n != file.size) return false;
    out[n] = '\0';
    return true;
}

static bool mentions(const char *needle) {
    return strstr(mock_apps_last_line(), needle) != NULL;
}

void test_apps_organizer(void) {
    char text[APP_READ_MAX + 1];
    char command[256];

    /* Todo: add, done, undo, delete and purge round-trip through the app. */
    reset_card();
    CHECK(put_file("/TODO.TXT", "[ ] one\n[x] two\n"));
    app_todo("add three");
    CHECK(mentions("task added"));
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "[ ] one\n[x] two\n[ ] three\n");

    app_todo("done 3");
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "[ ] one\n[x] two\n[x] three\n");

    app_todo("undo 2");
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "[ ] one\n[ ] two\n[x] three\n");

    app_todo("del 1");
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "[ ] two\n[x] three\n");

    app_todo("purge");
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "[ ] two\n");

    /* Index arguments must be complete and in range. */
    app_todo("del x");
    CHECK(mentions("usage: todo done N"));
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "[ ] two\n");

    /* A reboot (remount) preserves the committed document. */
    CHECK_EQ(fat_mount(), FAT_OK);
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "[ ] two\n");

    /* Field limits reject without rewriting the file. */
    memset(command, 'a', 95);
    command[95] = '\0';
    snprintf(text, sizeof text, "add %s", command);
    app_todo(text);
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK(strstr(text, "aaaaaaaaaaaaaaaaaaaa") != NULL);

    reset_card();
    CHECK(put_file("/TODO.TXT", "[ ] two\n"));
    memset(command, 'a', 96);
    command[96] = '\0';
    snprintf(text, sizeof text, "add %s", command);
    app_todo(text);
    CHECK(mentions("empty or too long"));
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "[ ] two\n");

    /* Malformed input is refused and the original bytes survive. */
    reset_card();
    CHECK(put_file("/TODO.TXT", "[ ]\n"));
    app_todo("add later");
    CHECK(mentions("invalid or excess records"));
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "[ ]\n");

    /* A card read failure refuses the mutation before any write. */
    reset_card();
    CHECK(put_file("/TODO.TXT", "[ ] keep\n"));
    test_sd_fail_reads(true);
    app_todo("done 1");
    test_sd_fail_reads(false);
    CHECK(mentions("read failed"));
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "[ ] keep\n");

    /* A card write failure reports an error and leaves the original. */
    reset_card();
    CHECK(put_file("/TODO.TXT", "[ ] keep\n"));
    test_sd_fail_writes(true);
    app_todo("done 1");
    test_sd_fail_writes(false);
    CHECK(mentions("save failed"));
    CHECK(get_file("/TODO.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "[ ] keep\n");

    /* Planner: comments, sorting, deletion and malformed refusals. */
    reset_card();
    CHECK(put_file("/PLANNER.TXT", "# agenda\n2024-05-02|b\n2024-05-01|a\n"));
    app_planner("add 2024-05-03 c");
    CHECK(mentions("entry added"));
    CHECK(get_file("/PLANNER.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "# agenda\n2024-05-01|a\n2024-05-02|b\n2024-05-03|c\n");

    app_planner("del 2");
    CHECK(get_file("/PLANNER.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "# agenda\n2024-05-01|a\n2024-05-03|c\n");

    app_planner("add 2023-02-29 x");
    CHECK(mentions("usage: planner add"));
    CHECK(get_file("/PLANNER.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "# agenda\n2024-05-01|a\n2024-05-03|c\n");

    reset_card();
    CHECK(put_file("/PLANNER.TXT", "not a record\n"));
    app_planner("add 2024-01-01 x");
    CHECK(mentions("invalid or excess records"));
    CHECK(get_file("/PLANNER.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "not a record\n");

    reset_card();
    CHECK(put_file("/PLANNER.TXT", "# only\n"));
    app_planner("add 2024-05-01 a");
    CHECK(get_file("/PLANNER.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "# only\n2024-05-01|a\n");

    /* Too many comments refuse a rewrite instead of dropping them. */
    reset_card();
    char comments[ORG_COMMENT_MAX * 8 + 1];
    size_t pos = 0;
    for (int i = 0; i < ORG_COMMENT_MAX + 1; i++)
        pos += (size_t)snprintf(comments + pos, sizeof comments - pos, "# c\n");
    CHECK(put_file("/PLANNER.TXT", comments));
    app_planner("add 2024-05-01 a");
    CHECK(mentions("comments exceed preservation capacity"));
    CHECK(get_file("/PLANNER.TXT", text, sizeof text));
    CHECK_STR_EQ(text, comments);

    /* Bookmarks: CWD capture, comments and overlong fields. */
    reset_card();
    CHECK(put_file("/BOOKMARKS.CFG", "# links\nhome|/home\n"));
    app_bookmarks("add work /work");
    CHECK(mentions("saved"));
    CHECK(get_file("/BOOKMARKS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "# links\nhome|/home\nwork|/work|/\n");

    app_bookmarks("del 1");
    CHECK(get_file("/BOOKMARKS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "# links\nwork|/work|/\n");

    app_bookmarks("add aaaaaaaaaaaaaaaaaaaaaaaa /x");
    CHECK(mentions("invalid or overlong field"));
    CHECK(get_file("/BOOKMARKS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "# links\nwork|/work|/\n");

    app_bookmarks("add bad a|b");
    CHECK(mentions("invalid or overlong field"));
    CHECK(get_file("/BOOKMARKS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "# links\nwork|/work|/\n");

    /* File bookmarks follow the same associations as the browser. */
    reset_card();
    mock_lcd_reset();
    mock_lcd_capture_on_clear(true);
    CHECK(put_file("/DEMO.BIN", "AB"));
    CHECK(put_file("/NOTE.TXT", "Hello"));
    app_bookmarks("add demo /DEMO.BIN");
    app_bookmarks("add note /NOTE.TXT");
    mock_apps_edit_text(true);
    mock_apps_push_key('q');
    app_bookmarks("open demo");
    CHECK_EQ(mock_apps_pending_keys(), 0);
    CHECK_STR_EQ(mock_apps_edited_path(), "");
    CHECK(strstr(mock_lcd_captured_row(0), "Hex") != NULL);
    CHECK(strstr(mock_lcd_captured_row(1), "41 42") != NULL);
    mock_apps_push_key('q');
    documents_open("/NOTE.TXT", "note.txt", true);
    CHECK_STR_EQ(mock_apps_edited_path(), "");
    CHECK(strstr(mock_lcd_captured_row(1), "Hello") != NULL);
    static uint8_t big[APP_READ_MAX + 1];
    memset(big, 'X', sizeof big);
    CHECK_EQ(fat_create("/BIG.TXT", big, sizeof big), FAT_OK);
    mock_apps_push_key('q');
    app_open("/BIG.TXT");
    CHECK_EQ(mock_apps_pending_keys(), 0);
    CHECK_STR_EQ(mock_apps_edited_path(), "");
    CHECK(strstr(mock_lcd_captured_row(1), "XXXX") != NULL);
    app_bookmarks("open note");
    CHECK_STR_EQ(mock_apps_edited_path(), "/NOTE.TXT");
    CHECK(get_file("/DEMO.BIN", text, sizeof text));
    CHECK_STR_EQ(text, "AB");
    mock_lcd_reset();

    /* Journal append preserves comments and existing entries. */
    reset_card();
    CHECK(put_file("/JOURNAL.TXT", "# journal\n2024-05-01|first\n"));
    app_journal("add 2024-05-02 second");
    CHECK(mentions("entry added"));
    CHECK(get_file("/JOURNAL.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "# journal\n2024-05-01|first\n2024-05-02|second\n");

    app_journal("add today entry");
    CHECK(get_file("/JOURNAL.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "# journal\n2024-05-01|first\n2024-05-02|second\n2026-12-13|today entry\n");

    memset(command, 'b', 96);
    command[96] = '\0';
    snprintf(text, sizeof text, "add 2024-05-03 %s", command);
    app_journal(text);
    CHECK(mentions("invalid date or overlong text"));
    CHECK(get_file("/JOURNAL.TXT", text, sizeof text));
    CHECK(strstr(text, "2024-05-03") == NULL);

    reset_card();
    CHECK(put_file("/JOURNAL.TXT", "# journal\nbogus\n"));
    app_journal("add refused");
    CHECK(mentions("invalid or excess records"));
    CHECK(get_file("/JOURNAL.TXT", text, sizeof text));
    CHECK_STR_EQ(text, "# journal\nbogus\n");

    /* Habits: calendar streaks, duplicate-day refusal and comments. */
    reset_card();
    CHECK(put_file("/HABITS.CFG", "# habits\nRun|0|none|0|0\n"));
    app_habits("done Run 2024-02-28");
    CHECK(get_file("/HABITS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "# habits\nRun|1|2024-02-28|1|1\n");

    app_habits("done Run 2024-02-29");
    CHECK(get_file("/HABITS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "# habits\nRun|2|2024-02-29|2|2\n");

    app_habits("done Run 2024-02-29");
    CHECK(mentions("already completed today"));
    CHECK(get_file("/HABITS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "# habits\nRun|2|2024-02-29|2|2\n");

    app_habits("done Run 2024-03-31");
    CHECK(get_file("/HABITS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "# habits\nRun|3|2024-03-31|1|2\n");

    app_habits("done Run 2024-03-01");
    CHECK(mentions("invalid date, earlier date"));
    CHECK(get_file("/HABITS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "# habits\nRun|3|2024-03-31|1|2\n");

    app_habits("add aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    CHECK(mentions("invalid or overlong name"));
    CHECK(get_file("/HABITS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "# habits\nRun|3|2024-03-31|1|2\n");

    reset_card();
    CHECK(put_file("/HABITS.CFG", "Run|x|none\n"));
    app_habits("done Run 2024-01-01");
    CHECK(mentions("invalid or excess records"));
    CHECK(get_file("/HABITS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "Run|x|none\n");

    /* A new habit can be added and completed using the mocked clock. */
    reset_card();
    app_habits("add Walk");
    CHECK(mentions("added"));
    app_habits("done Walk");
    CHECK(get_file("/HABITS.CFG", text, sizeof text));
    CHECK_STR_EQ(text, "Walk|1|2026-12-13|1|1\n");

    /* Organizer dashboard summarises every collection and dispatches. */
    reset_card();
    CHECK(put_file("/TODO.TXT", "[ ] one\n[x] two\n"));
    CHECK(put_file("/PLANNER.TXT", "2026-12-13|today\n2026-12-14|tomorrow\n"));
    CHECK(put_file("/JOURNAL.TXT", "2026-12-12|old\n2026-12-13|now\n"));
    CHECK(put_file("/HABITS.CFG", "Run|2|2026-12-13|2|2\n"));
    CHECK(put_file("/BOOKMARKS.CFG", "home|/home\n"));
    mock_apps_push_key('q');
    app_organizer("");
    const char *body_text = mock_apps_output();
    CHECK(strstr(body_text, "Date: 2026-12-13") != NULL);
    CHECK(strstr(body_text, "Tasks: 1 open of 2") != NULL);
    CHECK(strstr(body_text, "next: one") != NULL);
    CHECK(strstr(body_text, "Planner: 2 entries, 1 today") != NULL);
    CHECK(strstr(body_text, "Journal: 2 entries, 1 today") != NULL);
    CHECK(strstr(body_text, "latest: 2026-12-13  now") != NULL);
    CHECK(strstr(body_text, "Habits: 1 tracked, 1 done today") != NULL);
    CHECK(strstr(body_text, "Bookmarks: 1 saved") != NULL);

    mock_apps_push_key('t');
    mock_apps_push_key('q');
    app_organizer("");
    CHECK(strstr(mock_apps_output(), "2 total, 1 open") != NULL);

    app_organizer("tasks");
    CHECK(strstr(mock_apps_output(), "2 total, 1 open") != NULL);
    app_organizer("unknown");
    CHECK(strstr(mock_apps_last_line(), "usage: organizer") != NULL);
}
