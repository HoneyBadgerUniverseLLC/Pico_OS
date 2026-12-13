#include "core/source_split.h"
#include "test_util.h"

#include <string.h>

static int split(const char *text, char *out[8]) {
    static char buffer[256];
    snprintf(buffer, sizeof buffer, "%s", text);
    return source_split_statements(buffer, out, 8);
}

void test_source_split(void) {
    char *statements[8];
    char line[256];

    strcpy(line, "int x = 1; x = x + 1; print(x);");
    CHECK_EQ(source_split_statements(line, statements, 8), 3);
    CHECK_STR_EQ(statements[0], "int x = 1");
    CHECK_STR_EQ(statements[1], "x = x + 1");
    CHECK_STR_EQ(statements[2], "print(x)");

    strcpy(line, "  ; ; x = 1 ; ;  ");
    CHECK_EQ(source_split_statements(line, statements, 8), 1);
    CHECK_STR_EQ(statements[0], "x = 1");

    strcpy(line, "for (i = 0; i < 3; i = i + 1) print(i);");
    CHECK_EQ(source_split_statements(line, statements, 8), 1);
    CHECK_STR_EQ(statements[0], "for (i = 0; i < 3; i = i + 1) print(i)");

    strcpy(line, "print(\"a;b\"); x = 1;");
    CHECK_EQ(source_split_statements(line, statements, 8), 2);
    CHECK_STR_EQ(statements[0], "print(\"a;b\")");
    CHECK_STR_EQ(statements[1], "x = 1");

    strcpy(line, "print(\"a\\\";b\"); y = 2;");
    CHECK_EQ(source_split_statements(line, statements, 8), 2);
    CHECK_STR_EQ(statements[0], "print(\"a\\\";b\")");
    CHECK_STR_EQ(statements[1], "y = 2");

    strcpy(line, "x = 1; // comment; y = 2;");
    CHECK_EQ(source_split_statements(line, statements, 8), 1);
    CHECK_STR_EQ(statements[0], "x = 1");

    strcpy(line, "while (x) { a = 1; b = 2; } c = 3;");
    CHECK_EQ(source_split_statements(line, statements, 8), 2);
    CHECK_STR_EQ(statements[0], "while (x) { a = 1; b = 2; }");
    CHECK_STR_EQ(statements[1], "c = 3");

    strcpy(line, "if (x) { while (y) { a = 1; } } b = 2;");
    CHECK_EQ(source_split_statements(line, statements, 8), 2);
    CHECK_STR_EQ(statements[0], "if (x) { while (y) { a = 1; } }");
    CHECK_STR_EQ(statements[1], "b = 2");

    strcpy(line, "print(\"a//b\"); y = 2;");
    CHECK_EQ(source_split_statements(line, statements, 8), 2);
    CHECK_STR_EQ(statements[0], "print(\"a//b\")");

    strcpy(line, "   ");
    CHECK_EQ(source_split_statements(line, statements, 8), 0);
    strcpy(line, "// only a comment");
    CHECK_EQ(source_split_statements(line, statements, 8), 0);

    strcpy(line, "a; b; c;");
    CHECK_EQ(source_split_statements(line, statements, 2), -1);

    strcpy(line, "print(\"unterminated; still one");
    CHECK_EQ(source_split_statements(line, statements, 8), 1);

    strcpy(line, "x = (1; 2");
    CHECK_EQ(source_split_statements(line, statements, 8), 1);

    CHECK_EQ(source_split_statements(NULL, statements, 8), -1);
    CHECK_EQ(source_split_statements(line, NULL, 8), -1);
    CHECK_EQ(source_split_statements(line, statements, 0), -1);

    CHECK_EQ(split("one; two", statements), 2);
    CHECK_STR_EQ(statements[0], "one");
    CHECK_STR_EQ(statements[1], "two");
}
