#pragma once
/*
 * source_split.h — split one interactive source line into top-level
 * statements without touching semicolons inside strings or parentheses.
 */
#include <stddef.h>

/* Splits `line` in place at top-level ';' characters. A "//" comment
   outside quotes ends the line. Each statement is trimmed and
   NUL-terminated. Returns the statement count, 0 for a blank line, or -1
   when the line holds more than `max` statements. */
int source_split_statements(char *line, char **out, int max);
