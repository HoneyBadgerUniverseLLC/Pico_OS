/*
 * core/source_split.c — top-level statement splitting for TinyC.
 */
#include "core/source_split.h"

#include <stdbool.h>
#include <string.h>

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t' || *s == '\r')
        s++;
    size_t len = strlen(s);
    while (len > 0) {
        char c = s[len - 1];
        if (c != ' ' && c != '\t' && c != '\r') break;
        s[--len] = '\0';
    }
    return s;
}

int source_split_statements(char *line, char **out, int max) {
    if (!line || !out || max <= 0) return -1;

    bool quoted = false;
    bool escaped = false;
    for (char *p = line; *p; p++) {
        if (quoted) {
            if (escaped) escaped = false;
            else if (*p == '\\')
                escaped = true;
            else if (*p == '"')
                quoted = false;
        } else if (*p == '"') {
            quoted = true;
        } else if (p[0] == '/' && p[1] == '/') {
            *p = '\0';
            break;
        }
    }

    int count = 0;
    int depth = 0;
    int braces = 0;
    quoted = false;
    escaped = false;
    char *start = line;
    for (char *p = line;; p++) {
        bool at_end = *p == '\0';
        char *resume = NULL;
        if (!at_end) {
            if (quoted) {
                if (escaped) escaped = false;
                else if (*p == '\\')
                    escaped = true;
                else if (*p == '"')
                    quoted = false;
            } else if (*p == '"') {
                quoted = true;
            } else if (*p == '(') {
                depth++;
            } else if (*p == ')' && depth > 0) {
                depth--;
            } else if (*p == '{') {
                braces++;
            } else if (*p == '}' && braces > 0) {
                braces--;
                if (braces == 0) {
                    char *q = p + 1;
                    while (*q == ' ' || *q == '\t')
                        q++;
                    if (*q && *q != ';' && *q != '}' && q > p + 1) resume = q;
                }
            }
        }

        if (at_end || (*p == ';' && depth == 0 && braces == 0 && !quoted)) {
            if (!at_end) *p = '\0';
            char *statement = trim(start);
            if (*statement) {
                if (count >= max) return -1;
                out[count++] = statement;
            }
            if (at_end) break;
            start = p + 1;
        } else if (resume) {
            p[1] = '\0';
            char *statement = trim(start);
            if (*statement) {
                if (count >= max) return -1;
                out[count++] = statement;
            }
            start = resume;
            p = resume - 1;
        }
    }
    return count;
}
