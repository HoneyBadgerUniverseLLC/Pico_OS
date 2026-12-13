/*
 * test_basic.c — run every bundled BASIC sample through the real interpreter.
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

static void run_sample(const char *name) {
    const char *body = app_sample_body(name, NULL, NULL);
    CHECK(body != NULL);
    if (!body) return;

    reset_card();
    CHECK(put_file("/S.BAS", body));
    app_basic("/S.BAS");

    if (strstr(mock_apps_output(), "BASIC:") != NULL ||
        strstr(mock_apps_output(), "usage:") != NULL ||
        strstr(mock_apps_output(), "BREAK") != NULL) {
        fprintf(stderr, "sample %s failed:\n%s\noutput:\n%s", name, body, mock_apps_output());
    }
    CHECK(strstr(mock_apps_output(), "BASIC:") == NULL);
    CHECK(strstr(mock_apps_output(), "usage:") == NULL);
    CHECK(strstr(mock_apps_output(), "BREAK") == NULL);
}

void test_basic(void) {
    /* Every bundled program must run without a diagnostic. */
    static const struct {
        const char *name;
        const char *want;
    } cases[] = {
        {"hello.bas", "25"},        {"count.bas", "10"},
        {"fib.bas", "377"},         {"fizz.bas", "FIZZBUZZ"},
        {"primes.bas", "47"},       {"fact.bas", "3628800"},
        {"times.bas", "25"},        {"squares.bas", "144"},
        {"celsius.bas", "100"},     {"gcd.bas", "GCD(48,36) = 12"},
        {"bounce.bas", "O"},        {"roman.bas", "1000"},
        {"stats.bas", "SUM  = 23"}, {"loan.bas", "875"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        run_sample(cases[i].name);
        if (!printed(cases[i].want))
            fprintf(stderr, "sample %s output:\n%s", cases[i].name, mock_apps_output());
        CHECK(printed(cases[i].want));
    }

    /* Distinct single-letter variables keep the statistics correct. */
    run_sample("stats.bas");
    CHECK(printed("SUM  = 23"));
    CHECK(printed("MEAN = 4"));
    CHECK(printed("MIN  = 1"));
    CHECK(printed("MAX  = 9"));
    CHECK(printed("RANGE= 8"));

    /* The loan estimate uses integer arithmetic only. */
    run_sample("loan.bas");
    CHECK(printed("Interest:  500"));
    CHECK(printed("Total:     10500"));
    CHECK(printed("Payment:   875"));

    /* INPUT consumes a scripted answer; the guessing game ends on the first try. */
    const char *guess = app_sample_body("guess.bas", NULL, NULL);
    CHECK(guess != NULL);
    if (guess) {
        reset_card();
        CHECK(put_file("/S.BAS", guess));
        mock_apps_push_line("7");
        app_basic("/S.BAS");
        CHECK(printed("CORRECT IN 1 TRIES!"));
    }
}
