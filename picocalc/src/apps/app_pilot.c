/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (c) 2026 James Temple
 * Adapted from HB_PILOT b5ef0f7, ports/pico/pilot.c (portable dialect).
 */
#include "apps/app_internal.h"
#include "core/legacy_text.h"
#include "syscall.h"
#include <string.h>
/* HB PILOT 1.0: bounded portable console dialect, no libc dependency. */
#include <stdint.h>
#include <stddef.h>

#define LINES 24
#define WIDTH 64
#define DEPTH 16
typedef struct {
    void (*out)(const char *);
    int (*read)(const char *, char *, unsigned);
} Console;
static char program[LINES][WIDTH], answer[WIDTH], input[WIDTH];
static unsigned count, pc, depth, matched, vars[26], returns[DEPTH], seed;
static char strings[26][15];
static void copy(char *d, const char *s) {
    while ((*d++ = *s++)) {
    }
}
static int idx(char c) {
    return c >= 'A' && c <= 'Z' ? c - 'A' : -1;
}
static int digit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : -1;
}
static void number(Console *c, unsigned n) {
    char s[3];
    unsigned tens = 0;
    while (n >= 10) {
        n -= 10;
        ++tens;
    }
    s[0] = (char)('0' + tens);
    s[1] = (char)('0' + n);
    s[2] = 0;
    c->out(s);
}
static int operand(const char **p) {
    int i = idx(**p);
    if (i >= 0) {
        ++*p;
        return (int)vars[i];
    }
    i = digit(**p);
    if (i < 0) return -1;
    ++*p;
    int j = digit(**p);
    if (j >= 0) {
        ++*p;
        i = i * 10 + j;
    }
    return i;
}
static int label(char name) {
    for (unsigned i = 0; i < count; ++i)
        if (program[i][0] == '%' && program[i][1] == name && program[i][2] == ':') return (int)i;
    return -1;
}
static int match(const char *p) {
    while (*p) {
        unsigned i = 0;
        while (p[i] && p[i] != ',' && p[i] == answer[i])
            ++i;
        if (i && (!p[i] || p[i] == ',')) return 1;
        while (*p && *p != ',')
            ++p;
        if (*p) ++p;
    }
    return 0;
}
static void execute(Console *c) {
    pc = depth = matched = 0;
    seed = 165;
    answer[0] = 0;
    for (unsigned i = 0; i < 26; ++i) {
        vars[i] = 0;
        strings[i][0] = 0;
    }
    for (unsigned budget = 0; budget < 4096; ++budget) {
        if (pc >= count) goto end;
        const char *p = program[pc++];
        if(!editor_step(pc,p))return;
        if (*p == '%') {
            if (idx(p[1]) < 0 || p[2] != ':') goto bad;
            p += 3;
            if (!*p) continue;
        }
        char op = *p++;
        if (*p++ != ':') goto bad;
        while (op == 'Y' || op == 'N') {
            if (matched != (unsigned)(op == 'Y')) {
                op = 0;
                break;
            }
            if (!*p) goto bad;
            op = *p++;
            if (*p++ != ':') goto bad;
        }
        if (!op) continue;
        int i, a, b, target;
        char oper;
        switch (op) {
        case 'T':
            while (*p) {
                if (*p == '#') {
                    ++p;
                    i = idx(*p);
                    if (i < 0) goto bad;
                    ++p;
                    number(c, vars[i]);
                } else if (*p == '$') {
                    ++p;
                    i = idx(*p);
                    if (i < 0) goto bad;
                    ++p;
                    c->out(strings[i]);
                } else {
                    char s[2] = {*p++, 0};
                    c->out(s);
                }
            }
            c->out("\r\n");
            break;
        case 'A':
            i = -1;
            if (*p) {
                if (*p != '#' && *p != '$') goto bad;
                i = idx(p[1]);
                if (i < 0 || p[2]) goto bad;
            }
            if (c->read("? ", input, WIDTH) < 0) goto end;
            if (*p == '$') {
                unsigned j = 0;
                while (j < 14 && input[j]) {
                    strings[i][j] = input[j];
                    ++j;
                }
                strings[i][j] = 0;
                break;
            }
            if (i >= 0) {
                a = digit(input[0]);
                if (a < 0) goto bad;
                if (input[1]) {
                    b = digit(input[1]);
                    if (b < 0 || input[2]) goto bad;
                    a = a * 10 + b;
                }
                vars[i] = (unsigned)a;
            } else {
                unsigned j = 0;
                while (j < 48 && input[j]) {
                    answer[j] = input[j];
                    ++j;
                }
                answer[j] = 0;
            }
            break;
        case 'M':
            matched = (unsigned)match(p);
            break;
        case 'B':
        case 'Z':
            i = idx(*p);
            if (i < 0 || p[1]) goto bad;
            vars[i] = op == 'Z' ? 0 : (vars[i] == 99 ? 0 : vars[i] + 1);
            break;
        case 'J':
        case 'U':
            if (idx(*p) < 0 || p[1]) goto bad;
            target = label(*p);
            if (target < 0) goto bad;
            if (op == 'U') {
                if (depth == DEPTH) goto bad;
                returns[depth++] = pc;
            }
            pc = (unsigned)target;
            break;
        case 'R':
            if (*p || !depth) goto bad;
            pc = returns[--depth];
            break;
        case 'C':
            i = idx(*p);
            if (i < 0 || p[1] != '=') goto bad;
            p += 2;
            a = operand(&p);
            if (a < 0) goto bad;
            if (*p) {
                oper = *p++;
                b = operand(&p);
                if (b < 0 || *p) goto bad;
                if (oper == '+') a += b;
                else if (oper == '-')
                    a += 100 - b;
                else if (oper == '*')
                    a *= b;
                else if (oper == '/') {
                    if (!b) {
                        c->out("DIVISION BY ZERO\r\n");
                        return;
                    }
                    int q = 0;
                    while (a >= b) {
                        a -= b;
                        ++q;
                    }
                    a = q;
                } else
                    goto bad;
            }
            while (a >= 100)
                a -= 100;
            vars[i] = (unsigned)a;
            break;
        case 'X':
            a = operand(&p);
            if (a < 0 || !*p) goto bad;
            oper = *p++;
            b = operand(&p);
            if (b < 0 || *p) goto bad;
            if (oper == '=') matched = a == b;
            else if (oper == '<')
                matched = a < b;
            else if (oper == '>')
                matched = a > b;
            else
                goto bad;
            break;
        case 'Q':
            a = digit(p[0]);
            if (a < 0) goto bad;
            b = digit(p[1]);
            if (b < 0 || p[2]) goto bad;
            a = a * 10 + b;
            if (!a) goto bad;
            do {
                seed = (seed >> 1) ^ ((seed & 1) ? 0xb8 : 0);
            } while (seed > (unsigned)a);
            vars[25] = seed - 1;
            break;
        case 'E':
            goto end;
        default:
            goto bad;
        }
    }
    c->out("[STEP LIMIT]\r\n");
    return;
bad:
    c->out("PILOT instruction "); number(c,pc); c->out(" ");
    c->out("[PILOT ERROR]\r\n");
    return;
end:
    c->out("[END]\r\n");
}
static int editor(Console *c) {
    count = 0;
    c->out("HB PILOT 1.0.1 / Satchel/OS\r\n/RUN /LIST /NEW /DROP /QUIT\r\n");
    for (;;) {
        int n = c->read("PILOT> ", input, WIDTH);
        if (n < 0) return 0;
        if (n == 0) continue;
        if (input[0] == '/') {
            if (ci_eq(input, "/QUIT")) return 0;
            if (ci_eq(input, "/RUN")) execute(c);
            else if (ci_eq(input, "/NEW"))
                count = 0;
            else if (ci_eq(input, "/DROP")) {
                if (count) --count;
            } else if (ci_eq(input, "/LIST")) {
                for (unsigned i = 0; i < count; ++i) {
                    c->out(program[i]);
                    c->out("\r\n");
                }
            } else
                c->out("Commands: /RUN /LIST /NEW /DROP /QUIT\r\n");
        } else if (count == LINES)
            c->out("Program full (24 lines).\r\n");
        else
            copy(program[count++], input);
    }
}

static void pilot_print(const char *text) {
    sys_print(text);
}

static int pilot_read(const char *prompt, char *line, unsigned capacity) {
    return app_read_line(prompt, line, capacity);
}

void app_pilot_source(char *source) {
    Console console = {pilot_print, pilot_read};
    count = 0;
    while (*source) {
        size_t length = strcspn(source, "\r\n");
        if (length) {
            if (length >= WIDTH || count == LINES) {
                print_line("pilot: limit 24 lines, 63 chars each");
                return;
            }
            memcpy(program[count], source, length);
            program[count++][length] = 0;
        }
        source += length;
        source += strspn(source, "\r\n");
    }
    execute(&console);
}

void app_pilot(const char *arg) {
    Console console = {pilot_print, pilot_read};
    const char *path = skip_ws(arg ? arg : "");
    if (!*path) {
        editor(&console);
        return;
    }
    if (ci_eq(path, "-demo")) {
        copy(program[0], "T:HELLO FROM HB PILOT");
        copy(program[1], "C:A=6*7");
        copy(program[2], "T:6 TIMES 7 IS #A");
        count = 3;
        execute(&console);
        return;
    }

    char absolute[APP_TOKEN_MAX];
    if (strlen(path) >= sizeof absolute) {
        print_line("pilot: path too long");
        return;
    }
    app_make_abs(path, absolute, sizeof absolute);
    char *source = (char *)g_app_io_buf;
    if (legacy_text_read(absolute, source, APP_READ_MAX + 1) <= 0) {
        print_line("pilot: missing, empty or unreadable source");
        return;
    }
    app_pilot_source(source);
}
