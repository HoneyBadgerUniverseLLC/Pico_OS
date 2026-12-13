/*
 * test_forth.c — run Forth source files through the real interpreter.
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

static bool printed(const char *needle) {
    return strstr(mock_apps_output(), needle) != NULL;
}

static void run_forth(const char *source) {
    reset_card();
    CHECK(put_file("/T.FTH", source));
    app_forth("/T.FTH");
}

void test_forth(void) {
    run_forth("1 2 + .");
    CHECK(printed("3 "));

    run_forth("10 3 / .");
    CHECK(printed("3 "));

    run_forth("10 3 mod .");
    CHECK(printed("1 "));

    run_forth("5 dup * .");
    CHECK(printed("25 "));

    run_forth("7 3 swap - .");
    CHECK(printed("-4 "));

    run_forth("1 2 over + + .");
    CHECK(printed("4 "));

    run_forth(": sq dup * ; 6 sq .");
    CHECK(printed("36 "));

    run_forth(": inc 1 + ; 5 inc inc .");
    CHECK(printed("7 "));

    run_forth("2 3 < .");
    CHECK(printed("-1 "));

    /* The stack is LIFO: the last value pushed is emitted first. */
    run_forth("65 66 emit emit");
    CHECK(printed("BA"));

    /* Backslash comments run to the end of the line. */
    run_forth("\\ ignored words\n2 2 + .");
    CHECK(printed("4 "));

    /* bye stops the file before later words run. */
    run_forth("1 2 + bye 9 .");
    CHECK(!printed("9 "));

    /* An unknown word is reported instead of being ignored. */
    run_forth("bogus");
    CHECK(printed("bogus ?"));
}
