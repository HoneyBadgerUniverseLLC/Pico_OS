/*
 * test_app_editor.c — line editor buffer execution through Tiny C.
 */
#include "apps.h"
#include "apps/app_internal.h"
#include "fat.h"
#include "mock_apps.h"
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

static bool printed(const char *needle) {
    return strstr(mock_apps_output(), needle) != NULL;
}

void test_app_editor(void) {
    char text[256];
    reset_card();
    CHECK(put_file("/BLANK.TC", "\n\nprint(70+3);\n\nprint(70+4);"));
    mock_apps_push_line("step tcc");
    mock_apps_push_line("");
    mock_apps_push_line("c");
    mock_apps_push_line("quit!");
    app_edit("/BLANK.TC");
    CHECK(printed("[3]"));
    CHECK(printed("[5]"));
    CHECK(printed("73\n"));
    CHECK(printed("74\n"));
    const char *steps[] = {"step basic", "step forth", "step pilot", "step tcc"};
    const char *sources[] = {"10 PRINT 9876", "9876 .", "T:9876", "print(9876);"};
    for (int k = 0; k < 4; k++) {
        reset_card();
        CHECK(put_file("/TRACE.TXT", sources[k]));
        mock_apps_push_line("append ");
        mock_apps_push_line(".");
        mock_apps_push_line(steps[k]);
        mock_apps_push_line("q");
        mock_apps_push_line("save");
        mock_apps_push_line("quit!");
        app_edit("/TRACE.TXT");
        CHECK(printed("Stopped"));
        CHECK(get_file("/TRACE.TXT", text, sizeof text));
        CHECK(strstr(text, sources[k]) != NULL);
    }
    const char *const runs[] = {"run basic", "run forth", "run pilot"};
    const char *const programs[] = {"append 10 PRINT 4321", "append 4321 .", "append T:4321"};
    for (int i = 0; i < 3; i++) {
        reset_card();
        CHECK(put_file("/RUN.TXT", ""));
        mock_apps_push_line(programs[i]);
        mock_apps_push_line(runs[i]);
        mock_apps_push_line("save");
        mock_apps_push_line("quit!");
        app_edit("/RUN.TXT");
        CHECK(printed("4321"));
        CHECK(get_file("/RUN.TXT", text, sizeof text));
        CHECK(strstr(text, programs[i] + 7) != NULL);
    }

    /* `run` executes the buffer, including a line appended but not saved. */
    reset_card();
    CHECK(put_file("/P.TC", "int x = 2;\n"));
    mock_apps_push_line("append print(x + 3);");
    mock_apps_push_line("run");
    mock_apps_push_line("quit!");
    app_edit("/P.TC");
    CHECK(printed("5\n"));

    /* Running must not write the buffer: the file keeps its one saved line. */
    CHECK(get_file("/P.TC", text, sizeof text));
    CHECK_STR_EQ(text, "int x = 2;\n");

    /* `tcc` is an alias for `run`. */
    reset_card();
    CHECK(put_file("/Q.TC", "int y = 7;\n"));
    mock_apps_push_line("append print(y * 2);");
    mock_apps_push_line("tcc");
    mock_apps_push_line("quit!");
    app_edit("/Q.TC");
    CHECK(printed("14\n"));

    /* A dirty quit offers save, discard or cancel. */
    reset_card();
    CHECK(put_file("/D.TC", "int x = 1;"));
    mock_apps_push_line("append int y = 2;");
    mock_apps_push_line("quit");
    mock_apps_push_key('d');
    app_edit("/D.TC");
    CHECK(get_file("/D.TC", text, sizeof text));
    CHECK_STR_EQ(text, "int x = 1;");

    reset_card();
    CHECK(put_file("/C.TC", "int x = 1;"));
    mock_apps_push_line("append int y = 2;");
    mock_apps_push_line("quit");
    mock_apps_push_key('c');
    mock_apps_push_line("quit!");
    app_edit("/C.TC");
    CHECK(printed("cancelled"));

    reset_card();
    CHECK(put_file("/S.TC", "int x = 1;"));
    mock_apps_push_line("append int y = 2;");
    mock_apps_push_line("quit");
    mock_apps_push_key('s');
    app_edit("/S.TC");
    CHECK(get_file("/S.TC", text, sizeof text));
    CHECK_STR_EQ(text, "int x = 1;\nint y = 2;");

    /* An empty buffer reports instead of running. */
    reset_card();
    mock_apps_push_line("run");
    mock_apps_push_line("quit!");
    app_edit("/NEW.TC");
    CHECK(printed("nothing to run"));

    /* A buffer grown past the run arena is refused, not truncated. */
    reset_card();
    static char big[4096];
    size_t n = 0;
    for (int i = 0; i < 40; i++) {
        memset(big + n, 'a', 95);
        n += 95;
        big[n++] = '\n';
    }
    big[n] = '\0';
    CHECK(fat_create("/BIG.TC", (const uint8_t *)big, (uint32_t)n) == FAT_OK);
    for (int i = 0; i < 4; i++) {
        char payload[96];
        memset(payload, 'b', 95);
        payload[95] = '\0';
        char line[128];
        snprintf(line, sizeof line, "append %s", payload);
        mock_apps_push_line(line);
    }
    mock_apps_push_line("run");
    mock_apps_push_line("quit!");
    app_edit("/BIG.TC");
    CHECK(printed("size limit"));
}
