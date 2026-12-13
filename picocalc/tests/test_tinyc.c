#include "apps/app_internal.h"
#include "fat.h"
#include "mock_apps.h"
#include "syscall.h"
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

static void run(const char *program) {
    reset_card();
    CHECK(put_file("/T.TC", program));
    app_tinyc("/T.TC");
}

static void run_source(const char *program) {
    reset_card();
    char source[256];
    snprintf(source, sizeof source, "%s", program);
    app_tinyc_source(source);
}

void test_tinyc(void) {
    /* The editor entry point runs a buffer without reading the card. */
    run_source("clear; int x = 1;\nprint(x + 1);");
    CHECK_STR_EQ(mock_apps_output(), "TinyC: state cleared\n2\n");

    run_source("int x = 1;\nbad statement\n");
    CHECK(strstr(mock_apps_output(), "TinyC: line 2: unknown statement") != NULL);

    /* Ctrl-C is polled even when no shell line reader is active. */
    reset_card();
    char loop_src[] = "int i = 0;\nwhile (i < 1000000) { i = i + 1; }\nprint(i);\n";
    mock_apps_push_key(0x03);
    app_tinyc_source(loop_src);
    CHECK(strstr(mock_apps_output(), "interrupted") != NULL);

    /* Multiple statements on one line. */
    run("int x = 1; x = x + 4; print(x);\n");
    CHECK_STR_EQ(mock_apps_output(), "5\n");

    /* Multi-line braced loop and string output. */
    run("int i = 0;\n"
        "while (i < 3) {\n"
        "  print(i);\n"
        "  i = i + 1;\n"
        "}\n"
        "print(\"done\");\n");
    CHECK_STR_EQ(mock_apps_output(), "0\n1\n2\ndone\n");

    /* Arrays in assignments and expressions, plus nested blocks. */
    run("int a[8];\n"
        "int i = 2;\n"
        "while (i < 8) { a[i] = 1; i = i + 1; }\n"
        "i = 2;\n"
        "while (i < 8) {\n"
        "  int j = i + i;\n"
        "  while (j < 8) { a[j] = 0; j = j + i; }\n"
        "  i = i + 1;\n"
        "}\n"
        "i = 2;\n"
        "while (i < 8) {\n"
        "  if (a[i]) { print(i); }\n"
        "  i = i + 1;\n"
        "}\n");
    CHECK_STR_EQ(mock_apps_output(), "2\n3\n5\n7\n");

    /* Every shipped Tiny C sample runs without a diagnostic. */
    static const char *const samples[] = {
        "tinyc.tc", "sieve.tc", "bits.tc", "sort.tc", "fib.tc", "roman.tc", "stack.tc", "sieve2.tc",
    };
    for (size_t i = 0; i < sizeof samples / sizeof samples[0]; i++) {
        const char *body = app_sample_body(samples[i], NULL, NULL);
        CHECK(body != NULL);
        if (!body) continue;
        run(body);
        if (strstr(mock_apps_output(), "TinyC:") != NULL) {
            fprintf(stderr, "sample %s program:\n%s\noutput:\n%s", samples[i], body,
                    mock_apps_output());
        }
        CHECK(strstr(mock_apps_output(), "TinyC:") == NULL);
    }

    /* Diagnostics name the file line. */
    run("int x = 1;\n"
        "bad statement\n");
    CHECK(strstr(mock_apps_output(), "TinyC: line 2: unknown statement") != NULL);

    /* The loop guard is reported instead of stopping silently. */
    run("int i = 0;\n"
        "while (i < 5000) {\n"
        "  i = i + 1;\n"
        "}\n");
    CHECK(strstr(mock_apps_output(), "loop limit reached (1024 iterations)") != NULL);

    /* An unterminated block is refused. */
    run("while (1) {\n"
        "  print(1);\n");
    CHECK(strstr(mock_apps_output(), "missing '}'") != NULL);

    /* Cancellation is honoured before the next line. */
    reset_card();
    CHECK(put_file("/T.TC", "print(1);\nprint(2);\n"));
    _sys_interrupted = true;
    app_tinyc("/T.TC");
    _sys_interrupted = false;
    CHECK(strstr(mock_apps_output(), "interrupted") != NULL);
    CHECK(strstr(mock_apps_output(), "1\n") == NULL);
}
