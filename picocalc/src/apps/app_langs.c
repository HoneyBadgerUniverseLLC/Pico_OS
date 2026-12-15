/*
 * apps/app_langs.c — BASIC, TinyC, calculator, scripts, and samples.
 */
#include "apps.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/app_internal.h"
#include "audio.h"
#include "core/expr.h"
#include "core/source_split.h"
#include "core/gfx.h"
#include "gfx_lcd.h"
#include "lcd.h"
#include "shell.h"
#include "syscall.h"

typedef struct {
    int number;
    char text[APP_TOKEN_MAX];
} basic_line_t;

typedef struct {
    int var_index;
    int limit;
    int step;
    int for_pc;
} basic_for_t;

typedef struct {
    int vars[26];
    bool stop;
    basic_for_t loops[BASIC_STACK_MAX];
    int loop_top;
    int gosub_stack[BASIC_STACK_MAX];
    int gosub_top;
} basic_env_t;
typedef struct {
    bool used;
    char name[16];
    int value;
    bool is_array;
    int array[16];
    int array_len;
} tinyc_var_t;
typedef struct {
    tinyc_var_t vars[TINYC_VAR_MAX];
    bool stop;
    bool brk;
    bool cont;
} tinyc_env_t;
static int expr_lookup_tinyc(void *ctx, const char *name, size_t len);
static int expr_lookup_basic(void *ctx, const char *name, size_t len);
static void tinyc_set_var(tinyc_env_t *env, const char *name, int value);
static int tinyc_eval(const char *expr, bool *ok);
static void tinyc_show_vars(void);

static basic_line_t *g_basic_program;
static int g_basic_capacity;
static int g_basic_count = 0;
static basic_env_t g_basic_env;
static tinyc_env_t g_tinyc_env;
static int g_tinyc_line;
static char g_tinyc_block[1024];
#define TINYC_LINE_STMTS 8

/* Net brace depth of a line, ignoring strings and // comments. */
static int tinyc_brace_delta(const char *s) {
    int delta = 0;
    bool quoted = false;
    bool escaped = false;
    for (; *s; s++) {
        if (quoted) {
            if (escaped) escaped = false;
            else if (*s == '\\') escaped = true;
            else if (*s == '"') quoted = false;
        } else if (*s == '"') {
            quoted = true;
        } else if (s[0] == '/' && s[1] == '/') {
            break;
        } else if (*s == '{') {
            delta++;
        } else if (*s == '}') {
            delta--;
        }
    }
    return delta;
}

static void tinyc_exec_line(char *line);
static bool tinyc_interrupt(void);

static void tinyc_error(const char *message) {
    char out[96];
    if (g_tinyc_line > 0)
        snprintf(out, sizeof out, "TinyC: line %d: %s", g_tinyc_line, message);
    else
        snprintf(out, sizeof out, "TinyC: %s", message);
    print_line(out);
}

/* ---- BASIC graphics mode --------------------------------------------- */

static gfx_surface_t *g_basic_gfx;   /* NULL while in text mode */
static uint8_t *g_basic_gfx_block;   /* single allocation: struct + pixels */
static uint16_t g_basic_gfx_size;
static uint8_t g_basic_pen = 7;      /* default palette index (white) */
static bool g_basic_gfx_dirty;

static void _basic_gfx_flush(void) {
    if (!g_basic_gfx_dirty) return;
    g_basic_gfx_dirty = false;
    if (g_basic_gfx) {
        int origin = (LCD_WIDTH - g_basic_gfx_size) / 2;
        gfx_present_lcd_dirty(g_basic_gfx, origin, origin);
    }
}

static void _basic_gfx_exit(void) {
    g_basic_gfx_dirty = false;
    if (g_basic_gfx) {
        free(g_basic_gfx_block);
        g_basic_gfx_block = NULL;
        g_basic_gfx = NULL;
        g_basic_gfx_size = 0;
    }
}

static void _basic_gfx_enter(int size) {
    _basic_gfx_exit();
    if (size <= 0) size = 160;
    if (size < 8) size = 8;
    if (size > LCD_WIDTH) size = LCD_WIDTH;

    uint8_t *block = (uint8_t *)malloc(sizeof(gfx_surface_t) + (size_t)size * (size_t)size);
    if (!block) {
        print_line("BASIC: not enough RAM for GR; try a smaller size");
        return;
    }
    gfx_surface_t *surface = (gfx_surface_t *)block;
    if (!gfx_surface_init(surface, block + sizeof(gfx_surface_t), (uint16_t)size,
                          (uint16_t)size)) {
        free(block);
        return;
    }
    g_basic_gfx = surface;
    g_basic_gfx_block = block;
    g_basic_gfx_size = (uint16_t)size;
    g_basic_pen = 7;
    gfx_palette_reset();
    gfx_clear(surface, 0);
    gfx_present_lcd_full(surface, (LCD_WIDTH - size) / 2, (LCD_HEIGHT - size) / 2);
}

/* Comma-separated expression arguments: `PSET X+1, Y*2, C`. Returns the
   count or -1 when an expression fails to parse. */
static int _expr_args(const char *text, int *out, int max) {
    int count = 0;
    const char *p = skip_ws(text);
    while (count < max && *p) {
        int depth = 0;
        const char *end = p;
        while (*end) {
            if (*end == '(') depth++;
            else if (*end == ')' && depth > 0) depth--;
            else if (*end == ',' && depth == 0) break;
            end++;
        }
        char segment[48];
        size_t len = (size_t)(end - p);
        if (len >= sizeof segment) return -1;
        memcpy(segment, p, len);
        segment[len] = '\0';
        bool ok = false;
        int value = expr_eval(skip_ws(segment), expr_lookup_basic, &g_basic_env, &ok);
        if (!ok) return -1;
        out[count++] = value;
        if (*end == ',') p = skip_ws(end + 1);
        else break;
    }
    return count;
}

void app_calc(const char *arg) {
    const char *s = skip_ws(arg);
    if (*s) {
        char name[16] = {0};
        const char *p = s;
        if (isalpha((unsigned char)*p) || *p == '_') {
            size_t i = 0;
            while ((isalnum((unsigned char)*p) || *p == '_') && i + 1 < sizeof name) {
                name[i++] = *p++;
            }
            name[i] = '\0';
            p = skip_ws(p);
            if (*p == '=' && p[1] != '=') {
                bool ok = false;
                int value = tinyc_eval(p + 1, &ok);
                if (!ok) { print_line("calc: bad expression"); return; }
                tinyc_set_var(&g_tinyc_env, name, value);
                tinyc_set_var(&g_tinyc_env, "ans", value);
                char out[64];
                snprintf(out, sizeof out, "%s = %d", name, value);
                print_line(out);
                return;
            }
        }
        bool ok = false;
        int value = tinyc_eval(s, &ok);
        if (!ok) { print_line("calc: bad expression"); return; }
        tinyc_set_var(&g_tinyc_env, "ans", value);
        char out[48];
        snprintf(out, sizeof out, "%d", value);
        print_line(out);
        return;
    }
    print_line("Satchel/OS calc");
    print_line("Enter EXPR or NAME = EXPR. Commands: vars, clear, exit");
    while (1) {
        char line[APP_TOKEN_MAX];
        if (app_read_line("calc> ", line, sizeof line) < 0) break;
        rtrim_in_place(line);
        const char *expr = skip_ws(line);
        if (!*expr) continue;
        if (ci_eq(expr, "exit") || ci_eq(expr, "quit") || ci_eq(expr, "bye")) break;
        if (ci_eq(expr, "vars")) { tinyc_show_vars(); continue; }
        if (ci_eq(expr, "clear")) {
            memset(&g_tinyc_env, 0, sizeof g_tinyc_env);
            print_line("calc: variables cleared");
            continue;
        }
        app_calc(expr);
    }
}

const char *app_sample_body(const char *name, const char **default_path, const char **kind) {
    if (!name || !*name || ci_eq(name, "list")) return NULL;

    if (ci_eq(name, "hello.bas") || ci_eq(name, "hello") || ci_eq(name, "basic-hello")) {
        if (default_path) *default_path = "HELLO.BAS";
        if (kind) *kind = "basic";
        return "10 PRINT \"HELLO FROM PICOOS\"\n"
               "20 LET A = 5\n"
               "30 PRINT A * A\n"
               "40 END\n";
    }
    if (ci_eq(name, "count.bas") || ci_eq(name, "count")) {
        if (default_path) *default_path = "COUNT.BAS";
        if (kind) *kind = "basic";
        return "10 FOR A = 1 TO 10\n"
               "20 PRINT A\n"
               "30 NEXT A\n"
               "40 END\n";
    }
    if (ci_eq(name, "fib.bas") || ci_eq(name, "fibonacci") || ci_eq(name, "fib")) {
        if (default_path) *default_path = "FIB.BAS";
        if (kind) *kind = "basic";
        return "10 PRINT \"FIBONACCI SEQUENCE\"\n"
               "20 LET A = 0\n"
               "30 LET B = 1\n"
               "40 FOR I = 1 TO 15\n"
               "50 PRINT A\n"
               "60 LET C = A + B\n"
               "70 LET A = B\n"
               "80 LET B = C\n"
               "90 NEXT I\n"
               "100 END\n";
    }
    if (ci_eq(name, "fizz.bas") || ci_eq(name, "fizzbuzz") || ci_eq(name, "fizzbuzz.bas")) {
        if (default_path) *default_path = "FIZZ.BAS";
        if (kind) *kind = "basic";
        return "10 FOR N = 1 TO 30\n"
               "20 LET F = N - (N / 15) * 15\n"
               "30 IF F = 0 THEN PRINT \"FIZZBUZZ\"\n"
               "40 LET F = N - (N / 3) * 3\n"
               "50 IF F = 0 THEN GOTO 90\n"
               "60 LET F = N - (N / 5) * 5\n"
               "70 IF F = 0 THEN PRINT \"BUZZ\"\n"
               "80 GOTO 100\n"
               "90 LET F = N - (N / 5) * 5\n"
               "95 IF F = 0 THEN PRINT \"FIZZBUZZ\" ELSE PRINT \"FIZZ\"\n"
               "100 NEXT N\n"
               "110 END\n";
    }
    if (ci_eq(name, "primes.bas") || ci_eq(name, "primes")) {
        if (default_path) *default_path = "PRIMES.BAS";
        if (kind) *kind = "basic";
        return "10 PRINT \"PRIMES UP TO 50\"\n"
               "20 FOR N = 2 TO 50\n"
               "30 LET P = 1\n"
               "40 FOR D = 2 TO N - 1\n"
               "50 LET R = N - (N / D) * D\n"
               "60 IF R = 0 THEN LET P = 0\n"
               "70 NEXT D\n"
               "80 IF P = 1 THEN PRINT N\n"
               "90 NEXT N\n"
               "100 END\n";
    }
    if (ci_eq(name, "tinyc.tc") || ci_eq(name, "tinyc") || ci_eq(name, "demo.tc")) {
        if (default_path) *default_path = "DEMO.TC";
        if (kind) *kind = "tinyc";
        return "int x = 1;\n"
               "print(\"Tiny C demo\");\n"
               "print(x);\n"
               "x = x + 4;\n"
               "if (x > 2) print(x);\n"
               "vars\n";
    }
    if (ci_eq(name, "sieve.tc") || ci_eq(name, "sieve")) {
        if (default_path) *default_path = "SIEVE.TC";
        if (kind) *kind = "tinyc";
        return "int n = 30;\n"
               "int i = 2;\n"
               "int j = 0;\n"
               "int a[32];\n"
               "print(\"Primes to 30:\");\n"
               "while (i <= n) { a[i] = 1; i = i + 1; }\n"
               "i = 2;\n"
               "while (i <= n) {\n"
               "  if (a[i] == 1) {\n"
               "    print(i);\n"
               "    j = i + i;\n"
               "    while (j <= n) { a[j] = 0; j = j + i; }\n"
               "  }\n"
               "  i = i + 1;\n"
               "}\n";
    }
    if (ci_eq(name, "bits.tc") || ci_eq(name, "bitwise")) {
        if (default_path) *default_path = "BITS.TC";
        if (kind) *kind = "tinyc";
        return "int x = 0b10110011;\n"
               "int mask = 0x0F;\n"
               "int lo = x & mask;\n"
               "int hi = (x >> 4) & mask;\n"
               "print(\"byte:\"); print(x);\n"
               "print(\"low nibble:\"); print(lo);\n"
               "print(\"high nibble:\"); print(hi);\n"
               "print(\"x OR 0x40:\"); print(x | 0x40);\n"
               "print(\"x XOR 0xFF:\"); print(x ^ 0xFF);\n"
               "vars\n";
    }
    if (ci_eq(name, "calc.txt") || ci_eq(name, "calc") || ci_eq(name, "math")) {
        if (default_path) *default_path = "CALC.TXT";
        if (kind) *kind = "text";
        return "Try these in calc:\n"
               "ans = 7 * 8\n"
               "ans + 10\n"
               "(3 + 4) * 5\n"
               "2 ^ 10\n"
               "sqrt(144)\n"
               "sin(3.14159 / 2)\n";
    }
    if (ci_eq(name, "startup.sh") || ci_eq(name, "startup")) {
        if (default_path) *default_path = "STARTUP.SH";
        if (kind) *kind = "script";
        return "# Example startup script. Run with: script STARTUP.SH\n"
               "# For automatic startup use /PROFILE.CFG or:\n"
               "#   settings autorun STARTUP.SH\n"
               "echo Welcome to Satchel/OS\n"
               "date\n"
               "df\n"
               "echo Type  help  for commands\n";
    }
    /* Additional BASIC samples */
    if (ci_eq(name, "fact.bas") || ci_eq(name, "factorial")) {
        if (default_path) *default_path = "FACT.BAS";
        if (kind) *kind = "basic";
        return "10 PRINT \"FACTORIALS 1-10\"\n"
               "20 FOR N = 1 TO 10\n"
               "30 LET F = N\n"
               "40 GOSUB 200\n"
               "50 PRINT N; \" != \"; R\n"
               "60 NEXT N\n"
               "70 END\n"
               "200 REM FACTORIAL SUBROUTINE: IN=F, OUT=R\n"
               "210 LET R = 1\n"
               "220 LET I = 1\n"
               "230 IF I > F THEN RETURN\n"
               "240 LET R = R * I\n"
               "250 LET I = I + 1\n"
               "260 GOTO 230\n";
    }
    if (ci_eq(name, "times.bas") || ci_eq(name, "times") || ci_eq(name, "multiply")) {
        if (default_path) *default_path = "TIMES.BAS";
        if (kind) *kind = "basic";
        return "10 PRINT \"TIMES TABLE (1-5)\"\n"
               "20 FOR A = 1 TO 5\n"
               "30 FOR B = 1 TO 5\n"
               "40 PRINT A; \"x\"; B; \"=\"; A * B\n"
               "50 NEXT B\n"
               "60 NEXT A\n"
               "70 END\n";
    }
    if (ci_eq(name, "guess.bas") || ci_eq(name, "guessing")) {
        if (default_path) *default_path = "GUESS.BAS";
        if (kind) *kind = "basic";
        return "10 LET SECRET = 7\n"
               "20 LET TRIES = 0\n"
               "30 PRINT \"GUESS THE NUMBER (1-10)\"\n"
               "40 INPUT G\n"
               "50 LET TRIES = TRIES + 1\n"
               "60 IF G = SECRET THEN GOTO 100\n"
               "70 IF G < SECRET THEN PRINT \"TOO LOW\"\n"
               "80 IF G > SECRET THEN PRINT \"TOO HIGH\"\n"
               "90 GOTO 40\n"
               "100 PRINT \"CORRECT IN \"; TRIES; \" TRIES!\"\n"
               "110 END\n";
    }
    if (ci_eq(name, "squares.bas") || ci_eq(name, "squares")) {
        if (default_path) *default_path = "SQUARES.BAS";
        if (kind) *kind = "basic";
        return "10 PRINT \"PERFECT SQUARES\"\n"
               "20 FOR N = 1 TO 12\n"
               "30 PRINT N; \"^2 = \"; N * N\n"
               "40 NEXT N\n"
               "50 END\n";
    }
    if (ci_eq(name, "celsius.bas") || ci_eq(name, "temp") || ci_eq(name, "celsius")) {
        if (default_path) *default_path = "CELSIUS.BAS";
        if (kind) *kind = "basic";
        return "10 PRINT \"FAHRENHEIT TO CELSIUS\"\n"
               "20 FOR F = 32 TO 212 STEP 20\n"
               "30 LET C = (F - 32) * 5 / 9\n"
               "40 PRINT F; \"F = \"; C; \"C\"\n"
               "50 NEXT F\n"
               "60 END\n";
    }
    if (ci_eq(name, "gcd.bas") || ci_eq(name, "gcd")) {
        if (default_path) *default_path = "GCD.BAS";
        if (kind) *kind = "basic";
        return "10 PRINT \"GCD USING EUCLID'S ALGORITHM\"\n"
               "20 LET A = 48\n"
               "30 LET B = 36\n"
               "40 PRINT \"GCD(\"; A; \",\"; B; \") = \";\n"
               "50 IF B = 0 THEN GOTO 90\n"
               "60 LET T = B\n"
               "70 LET B = A - (A / B) * B\n"
               "80 LET A = T\n"
               "85 GOTO 50\n"
               "90 PRINT A\n"
               "100 END\n";
    }
    /* Additional TinyC samples */
    if (ci_eq(name, "sort.tc") || ci_eq(name, "bubblesort")) {
        if (default_path) *default_path = "SORT.TC";
        if (kind) *kind = "tinyc";
        return "int a[8];\n"
               "a[0]=5; a[1]=2; a[2]=8; a[3]=1;\n"
               "a[4]=9; a[5]=3; a[6]=7; a[7]=4;\n"
               "int n = 8;\n"
               "int i = 0;\n"
               "while (i < n - 1) {\n"
               "  int j = 0;\n"
               "  while (j < n - 1 - i) {\n"
               "    if (a[j] > a[j+1]) {\n"
               "      int t = a[j]; a[j] = a[j+1]; a[j+1] = t;\n"
               "    }\n"
               "    j = j + 1;\n"
               "  }\n"
               "  i = i + 1;\n"
               "}\n"
               "print(\"sorted:\");\n"
               "i = 0;\n"
               "while (i < n) { print(a[i]); i = i + 1; }\n";
    }
    if (ci_eq(name, "fib.tc") || ci_eq(name, "fibc")) {
        if (default_path) *default_path = "FIB.TC";
        if (kind) *kind = "tinyc";
        return "int a = 0;\n"
               "int b = 1;\n"
               "int i = 0;\n"
               "print(\"Fibonacci:\");\n"
               "while (i < 15) {\n"
               "  print(a);\n"
               "  int c = a + b;\n"
               "  a = b;\n"
               "  b = c;\n"
               "  i = i + 1;\n"
               "}\n";
    }
    /* New BASIC samples */
    if (ci_eq(name, "bounce.bas") || ci_eq(name, "bounce")) {
        if (default_path) *default_path = "BOUNCE.BAS";
        if (kind) *kind = "basic";
        return "10 REM Bouncing ball animation\n"
               "20 LET X = 1\n"
               "30 LET DX = 1\n"
               "40 FOR T = 1 TO 40\n"
               "50   FOR I = 1 TO X\n"
               "60     PRINT \" \";\n"
               "70   NEXT I\n"
               "80   PRINT \"O\"\n"
               "90   LET X = X + DX\n"
               "100  IF X > 20 THEN LET DX = -1\n"
               "110  IF X < 1  THEN LET DX = 1\n"
               "120 NEXT T\n"
               "130 END\n";
    }
    if (ci_eq(name, "roman.bas") || ci_eq(name, "roman")) {
        if (default_path) *default_path = "ROMAN.BAS";
        if (kind) *kind = "basic";
        return "10 REM Roman numeral values\n"
               "20 PRINT \"ROMAN NUMERAL VALUES\"\n"
               "30 PRINT \"M  = \"; 1000\n"
               "40 PRINT \"D  = \"; 500\n"
               "50 PRINT \"C  = \"; 100\n"
               "60 PRINT \"L  = \"; 50\n"
               "70 PRINT \"X  = \"; 10\n"
               "80 PRINT \"V  = \"; 5\n"
               "90 PRINT \"I  = \"; 1\n"
               "100 END\n";
    }
    if (ci_eq(name, "stats.bas") || ci_eq(name, "stats")) {
        if (default_path) *default_path = "STATS.BAS";
        if (kind) *kind = "basic";
        return "10 REM Statistics: mean and range\n"
               "20 LET A = 4\n"
               "30 LET B = 7\n"
               "40 LET C = 2\n"
               "50 LET D = 9\n"
               "60 LET E = 1\n"
               "70 LET S = A + B + C + D + E\n"
               "80 LET N = A\n"
               "90 LET X = A\n"
               "100 IF B < N THEN LET N = B\n"
               "110 IF B > X THEN LET X = B\n"
               "120 IF C < N THEN LET N = C\n"
               "130 IF C > X THEN LET X = C\n"
               "140 IF D < N THEN LET N = D\n"
               "150 IF D > X THEN LET X = D\n"
               "160 IF E < N THEN LET N = E\n"
               "170 IF E > X THEN LET X = E\n"
               "180 PRINT \"SUM  = \"; S\n"
               "190 PRINT \"MEAN = \"; S / 5\n"
               "200 PRINT \"MIN  = \"; N\n"
               "210 PRINT \"MAX  = \"; X\n"
               "220 PRINT \"RANGE= \"; X - N\n"
               "230 END\n";
    }
    if (ci_eq(name, "loan.bas") || ci_eq(name, "loan")) {
        if (default_path) *default_path = "LOAN.BAS";
        if (kind) *kind = "basic";
        return "10 REM Loan payment estimate\n"
               "20 LET P = 10000\n"
               "30 LET RATE = 5\n"
               "40 LET N = 12\n"
               "50 LET INTEREST = P * RATE / 100\n"
               "60 LET TOTAL = P + INTEREST\n"
               "70 LET M = TOTAL / N\n"
               "80 PRINT \"Principal: \"; P\n"
               "90 PRINT \"Rate:      \"; RATE; \"%\"\n"
               "100 PRINT \"Months:    \"; N\n"
               "110 PRINT \"Payment:   \"; M\n"
               "120 PRINT \"Interest:  \"; INTEREST\n"
               "130 PRINT \"Total:     \"; TOTAL\n"
               "140 END\n";
    }
    /* New TinyC samples */
    if (ci_eq(name, "roman.tc") || ci_eq(name, "romantc")) {
        if (default_path) *default_path = "ROMAN.TC";
        if (kind) *kind = "tinyc";
        return "int vals[7];\n"
               "vals[0]=1000; vals[1]=500; vals[2]=100;\n"
               "vals[3]=50;   vals[4]=10;  vals[5]=5; vals[6]=1;\n"
               "print(\"Roman numeral values:\");\n"
               "int i = 0;\n"
               "while (i < 7) {\n"
               "  print(vals[i]);\n"
               "  i = i + 1;\n"
               "}\n";
    }
    if (ci_eq(name, "stack.tc") || ci_eq(name, "stackdemo")) {
        if (default_path) *default_path = "STACK.TC";
        if (kind) *kind = "tinyc";
        return "// Stack simulation using an array\n"
               "int stk[16];\n"
               "int top = 0;\n"
               "stk[top] = 10; top = top + 1;\n"
               "stk[top] = 20; top = top + 1;\n"
               "stk[top] = 30; top = top + 1;\n"
               "print(\"Stack (top to bottom):\");\n"
               "while (top > 0) {\n"
               "  top = top - 1;\n"
               "  print(stk[top]);\n"
               "}\n";
    }
    if (ci_eq(name, "sieve2.tc") || ci_eq(name, "primesieve")) {
        if (default_path) *default_path = "SIEVE2.TC";
        if (kind) *kind = "tinyc";
        return "// Sieve of Eratosthenes up to 100\n"
               "int a[101];\n"
               "int i = 0;\n"
               "while (i <= 100) { a[i] = 1; i = i + 1; }\n"
               "a[0] = 0; a[1] = 0;\n"
               "int p = 2;\n"
               "while (p * p <= 100) {\n"
               "  if (a[p]) {\n"
               "    int m = p * p;\n"
               "    while (m <= 100) { a[m] = 0; m = m + p; }\n"
               "  }\n"
               "  p = p + 1;\n"
               "}\n"
               "print(\"Primes up to 100:\");\n"
               "i = 2;\n"
               "while (i <= 100) { if (a[i]) print(i); i = i + 1; }\n";
    }
    return NULL;
}

void app_samples(const char *arg) {
    char mode[APP_TOKEN_MAX];
    char name[APP_TOKEN_MAX];
    char path[APP_TOKEN_MAX];
    const char *s = next_token(arg, mode, sizeof mode);

    if (!*mode || ci_eq(mode, "list")) {
        print_line("Bundled samples:");
        print_line("  BASIC programs:");
        print_line("    hello.bas   - hello world and arithmetic");
        print_line("    count.bas   - FOR/NEXT counting loop");
        print_line("    fib.bas     - Fibonacci sequence");
        print_line("    fizz.bas    - FizzBuzz (1-30)");
        print_line("    primes.bas  - primes up to 50 by trial division");
        print_line("    fact.bas    - factorials 1-10 with GOSUB");
        print_line("    times.bas   - 5x5 multiplication table");
        print_line("    guess.bas   - interactive number guessing game");
        print_line("    squares.bas - perfect squares 1-12");
        print_line("    celsius.bas - Fahrenheit to Celsius table");
        print_line("    gcd.bas     - GCD via Euclid's algorithm");
        print_line("    bounce.bas  - bouncing ball animation");
        print_line("    roman.bas   - Roman numeral values");
        print_line("    stats.bas   - mean, min, max, range of five values");
        print_line("    loan.bas    - loan payment estimate");
        print_line("  Tiny C programs:");
        print_line("    tinyc.tc    - variables and conditionals demo");
        print_line("    sieve.tc    - prime sieve (Sieve of Eratosthenes)");
        print_line("    bits.tc     - bitwise AND/OR/XOR/shift demo");
        print_line("    sort.tc     - bubble sort of 8 integers");
        print_line("    fib.tc      - Fibonacci sequence in C");
        print_line("    roman.tc    - Roman numeral value table");
        print_line("    stack.tc    - stack simulation with an array");
        print_line("    sieve2.tc   - primes up to 100 (compact version)");
        print_line("  Other:");
        print_line("    calc.txt    - quick calculator cheat-sheet");
        print_line("    startup.sh  - example startup script");
        print_line("Use: samples show NAME  or  samples write NAME [PATH]  or  samples run NAME");
        return;
    }

    if (ci_eq(mode, "show")) {
        next_token(s, name, sizeof name);
        const char *def = NULL;
        const char *kind = NULL;
        const char *body = app_sample_body(name, &def, &kind);
        if (!body) {
            print_line("samples: unknown sample");
            return;
        }
        print_line(body);
        return;
    }

    if (ci_eq(mode, "write") || ci_eq(mode, "save") || ci_eq(mode, "install")) {
        s = next_token(s, name, sizeof name);
        next_token(s, path, sizeof path);
        const char *def = NULL;
        const char *kind = NULL;
        const char *body = app_sample_body(name, &def, &kind);
        if (!body) {
            print_line("samples: unknown sample");
            return;
        }
        if (!*path && def) copy_cstr(path, sizeof path, def);
        if (sys_fwrite(path, body, (uint32_t)strlen(body)) < 0) {
            print_line("samples: write failed");
            return;
        }
        char out[128];
        snprintf(out, sizeof out, "saved sample to %.80s (%.16s)", path, kind ? kind : "text");
        print_line(out);
        return;
    }

    if (ci_eq(mode, "run")) {
        next_token(s, name, sizeof name);
        const char *def = NULL;
        const char *kind = NULL;
        const char *body = app_sample_body(name, &def, &kind);
        if (!body) {
            print_line("samples: unknown sample");
            return;
        }
        if (!kind) return;
        if (def && sys_fwrite(def, body, (uint32_t)strlen(body)) >= 0) {
            if (ci_eq(kind, "basic")) app_basic(def);
            else if (ci_eq(kind, "tinyc")) app_tinyc(def);
            else if (ci_eq(kind, "script")) app_script(def);
            else print_line(body);
        } else {
            print_line("samples: could not stage sample file");
        }
        return;
    }

    print_line("usage: samples [list|show NAME|write NAME [PATH]|run NAME]");
}

static bool basic_name_is(const char *name, size_t len, const char *want) {
    size_t n = strlen(want);
    if (len != n) return false;
    for (size_t i = 0; i < n; i++) {
        if (tolower((unsigned char)name[i]) != tolower((unsigned char)want[i]))
            return false;
    }
    return true;
}

static int expr_lookup_basic(void *ctx, const char *name, size_t len) {
    basic_env_t *env = (basic_env_t *)ctx;
    if (!env || !name || !isalpha((unsigned char)name[0])) return 0;
    if (basic_name_is(name, len, "TIMER")) {
        return (int)(sys_time_ms() / 1000U) % 65536;
    }
    if (basic_name_is(name, len, "RND")) {
        return (int)((unsigned)rand() & 0x7FFFu);
    }
    int vi = toupper((unsigned char)name[0]) - 'A';
    if (vi < 0 || vi >= 26) return 0;
    return env->vars[vi];
}

static int tinyc_find_var(tinyc_env_t *env, const char *name, size_t len) {
    if (!env || !name || len == 0) return -1;
    for (int i = 0; i < TINYC_VAR_MAX; i++) {
        if (!env->vars[i].used) continue;
        if (strncmp(env->vars[i].name, name, len) == 0 && env->vars[i].name[len] == '\0')
            return i;
    }
    return -1;
}

static int tinyc_get_value(tinyc_env_t *env, const char *token) {
    char name[16];
    const char *br = strchr(token, '[');
    if (br) {
        size_t len = (size_t)(br - token);
        if (len >= sizeof name) len = sizeof name - 1;
        memcpy(name, token, len);
        name[len] = '\0';
        int idx = tinyc_find_var(env, name, strlen(name));
        if (idx < 0 || !env->vars[idx].is_array) return 0;
        char *close = strchr(br + 1, ']');
        if (!close) return 0;
        size_t ilen = (size_t)(close - (br + 1));
        char index_expr[64];
        if (ilen >= sizeof index_expr) return 0;
        memcpy(index_expr, br + 1, ilen);
        index_expr[ilen] = '\0';
        bool index_ok = false;
        int slot = tinyc_eval(index_expr, &index_ok);
        if (!index_ok || slot < 0 || slot >= env->vars[idx].array_len) return 0;
        return env->vars[idx].array[slot];
    }

    int idx = tinyc_find_var(env, token, strlen(token));
    return (idx >= 0) ? env->vars[idx].value : 0;
}

static int expr_lookup_tinyc(void *ctx, const char *name, size_t len) {
    tinyc_env_t *env = (tinyc_env_t *)ctx;
    char token[32];
    if (len >= sizeof token) len = sizeof token - 1;
    memcpy(token, name, len);
    token[len] = '\0';
    return tinyc_get_value(env, token);
}

static void tinyc_set_var(tinyc_env_t *env, const char *name, int value) {
    char base[16];
    copy_cstr(base, sizeof base, name);
    char *br = strchr(base, '[');
    if (br) *br = '\0';

    int idx = tinyc_find_var(env, base, strlen(base));
    if (idx < 0) {
        for (int i = 0; i < TINYC_VAR_MAX; i++) {
            if (!env->vars[i].used) {
                env->vars[i].used = true;
                copy_cstr(env->vars[i].name, sizeof env->vars[i].name, base);
                env->vars[i].is_array = false;
                env->vars[i].array_len = 0;
                idx = i;
                break;
            }
        }
    }
    if (idx < 0) return;

    if (br) {
        char *close = strchr(br + 1, ']');
        if (!close) return;
        size_t ilen = (size_t)(close - (br + 1));
        char index_expr[64];
        if (ilen >= sizeof index_expr) return;
        memcpy(index_expr, br + 1, ilen);
        index_expr[ilen] = '\0';
        bool index_ok = false;
        int slot = tinyc_eval(index_expr, &index_ok);
        if (index_ok && slot >= 0 && slot < 16) {
            env->vars[idx].is_array = true;
            if (slot + 1 > env->vars[idx].array_len) env->vars[idx].array_len = slot + 1;
            env->vars[idx].array[slot] = value;
        }
    } else {
        env->vars[idx].value = value;
    }
}

/* Evaluate an expression after replacing array references (a[i], a[j+1])
   with their integer values. expr_eval itself only reads scalars. */
static int tinyc_eval_depth(const char *expr, bool *ok, int depth) {
    if (ok) *ok = false;
    if (!expr || depth > 4) return 0;

    char expanded[APP_TOKEN_MAX];
    size_t out = 0;
    for (const char *p = expr; *p;) {
        if (isalpha((unsigned char)*p) || *p == '_') {
            const char *name = p;
            while (isalnum((unsigned char)*p) || *p == '_') p++;
            size_t nlen = (size_t)(p - name);
            if (*p == '[') {
                const char *close = strchr(p + 1, ']');
                if (close) {
                    size_t ilen = (size_t)(close - (p + 1));
                    char index_expr[64];
                    if (ilen < sizeof index_expr) {
                        memcpy(index_expr, p + 1, ilen);
                        index_expr[ilen] = '\0';
                        bool index_ok = false;
                        int index = tinyc_eval_depth(index_expr, &index_ok, depth + 1);
                        int vi = tinyc_find_var(&g_tinyc_env, name, nlen);
                        int value = 0;
                        if (index_ok && vi >= 0 && g_tinyc_env.vars[vi].is_array &&
                            index >= 0 && index < g_tinyc_env.vars[vi].array_len) {
                            value = g_tinyc_env.vars[vi].array[index];
                        }
                        char number[16];
                        int n = snprintf(number, sizeof number, "%d", value);
                        if (n < 0 || out + (size_t)n + 1 >= sizeof expanded) return 0;
                        memcpy(expanded + out, number, (size_t)n);
                        out += (size_t)n;
                        p = close + 1;
                        continue;
                    }
                }
            }
            if (out + nlen + 1 >= sizeof expanded) return 0;
            memcpy(expanded + out, name, nlen);
            out += nlen;
            continue;
        }
        if (out + 2 >= sizeof expanded) return 0;
        expanded[out++] = *p++;
    }
    expanded[out] = '\0';

    bool parsed = false;
    int value = expr_eval(expanded, expr_lookup_tinyc, &g_tinyc_env, &parsed);
    if (ok) *ok = parsed;
    return parsed ? value : 0;
}

static int tinyc_eval(const char *expr, bool *ok) {
    return tinyc_eval_depth(expr, ok, 0);
}

static const char *find_word_ci(const char *hay, const char *needle) {
    size_t nlen = strlen(needle);
    if (!hay || !needle || nlen == 0) return NULL;

    bool quoted = false;
    for (const char *p = hay; *p; p++) {
        if (*p == '"') {
            quoted = !quoted;
            continue;
        }
        if (quoted) continue;
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i != nlen) continue;

        char before = (p == hay) ? ' ' : p[-1];
        char after = p[nlen];
        if ((isalnum((unsigned char)before) || before == '_') ||
            (isalnum((unsigned char)after) || after == '_')) {
            continue;
        }
        return p;
    }
    return NULL;
}

static void basic_reset_program(void) {
    free(g_basic_program);
    g_basic_program = NULL;
    g_basic_capacity = 0;
    g_basic_count = 0;
}

static void basic_store_line(int number, const char *text) {
    int pos = 0;
    while (pos < g_basic_count && g_basic_program[pos].number < number) pos++;

    if (pos < g_basic_count && g_basic_program[pos].number == number) {
        if (!text || !*text) {
            memmove(&g_basic_program[pos], &g_basic_program[pos + 1],
                    (size_t)(g_basic_count - pos - 1) * sizeof g_basic_program[0]);
            g_basic_count--;
        } else {
            strncpy(g_basic_program[pos].text, text, sizeof g_basic_program[pos].text - 1);
            g_basic_program[pos].text[sizeof g_basic_program[pos].text - 1] = '\0';
        }
        return;
    }

    if (!text || !*text) return;
    if (g_basic_count >= BASIC_LINE_MAX) {
        print_line("BASIC: program storage full");
        return;
    }

    if (g_basic_count == g_basic_capacity) {
        int capacity = g_basic_capacity ? g_basic_capacity * 2 : 8;
        if (capacity > BASIC_LINE_MAX) capacity = BASIC_LINE_MAX;
        basic_line_t *grown = realloc(g_basic_program, (size_t)capacity * sizeof *grown);
        if (!grown) {
            print_line("BASIC: insufficient memory; existing program retained");
            return;
        }
        g_basic_program = grown;
        g_basic_capacity = capacity;
    }

    memmove(&g_basic_program[pos + 1], &g_basic_program[pos],
            (size_t)(g_basic_count - pos) * sizeof g_basic_program[0]);
    g_basic_program[pos].number = number;
    strncpy(g_basic_program[pos].text, text, sizeof g_basic_program[pos].text - 1);
    g_basic_program[pos].text[sizeof g_basic_program[pos].text - 1] = '\0';
    g_basic_count++;
}

static int basic_find_line(int number) {
    for (int i = 0; i < g_basic_count; i++) {
        if (g_basic_program[i].number == number) return i;
    }
    return -1;
}

static void basic_list_program(void) {
    for (int i = 0; i < g_basic_count; i++) {
        char line[APP_TOKEN_MAX + 32];
        snprintf(line, sizeof line, "%d %s", g_basic_program[i].number, g_basic_program[i].text);
        print_line(line);
    }
}

static bool basic_assign(const char *src) {
    const char *s = skip_ws(src);
    if (!isalpha((unsigned char)*s)) return false;

    char var = (char)toupper((unsigned char)*s++);
    while (isalnum((unsigned char)*s) || *s == '_') s++;
    s = skip_ws(s);
    if (*s != '=') return false;
    s++;

    bool ok = false;
    int value = expr_eval(s, expr_lookup_basic, &g_basic_env, &ok);
    if (!ok) {
        print_line("BASIC: bad expression");
        return true;
    }
    if (var < 'A' || var > 'Z') {
        print_line("BASIC: invalid variable");
        return true;
    }
    g_basic_env.vars[var - 'A'] = value;
    return true;
}


/* Comma-separated integer arguments, used by the hardware statements. */
static int _hw_args(const char *text, int *out, int max) {
    int count = 0;
    while (count < max) {
        const char *p = skip_ws(text);
        if (!*p) break;
        char *end = NULL;
        long value = strtol(p, &end, 0);
        if (end == p) break;
        out[count++] = (int)value;
        text = end;
        while (*text == ' ' || *text == '\t') text++;
        if (*text == ',') text++;
        else break;
    }
    return count;
}

/* End of one PRINT item: a separator at the top level, outside strings and
   parentheses. */
static const char *basic_print_item_end(const char *p) {
    int depth = 0;
    bool quoted = false;
    for (; *p; p++) {
        if (quoted) {
            if (*p == '"') quoted = false;
            continue;
        }
        if (*p == '"') quoted = true;
        else if (*p == '(') depth++;
        else if (*p == ')' && depth > 0) depth--;
        else if (depth == 0 && (*p == ';' || *p == ','))
            break;
    }
    return p;
}

/* Implements PRINT and ?: quoted text or an integer expression per item,
   joined by ';' (no gap) or ',' (one space). A trailing separator keeps the
   line open for the next PRINT. */
static void basic_print_list(const char *text) {
    const char *p = text;
    bool joined = false;
    for (;;) {
        p = skip_ws(p);
        if (*p == ';' || *p == ',') {
            if (*p == ',') sys_putchar(' ');
            joined = true;
            p++;
            continue;
        }
        if (!*p) break;
        joined = false;
        if (*p == '"') {
            p++;
            while (*p && *p != '"') sys_putchar(*p++);
            if (*p == '"') p++;
            continue;
        }
        const char *end = basic_print_item_end(p);
        char item[APP_TOKEN_MAX];
        size_t len = (size_t)(end - p);
        if (len >= sizeof item) len = sizeof item - 1;
        memcpy(item, p, len);
        item[len] = '\0';
        rtrim_in_place(item);
        bool ok = false;
        int value = expr_eval(item, expr_lookup_basic, &g_basic_env, &ok);
        if (!ok) {
            print_line("BASIC: bad expression");
            return;
        }
        char out[48];
        snprintf(out, sizeof out, "%d", value);
        sys_print(out);
        p = end;
    }
    if (!joined) sys_putchar('\n');
}

static void basic_exec_stmt(const char *stmt, int *pc) {
    char tok[APP_TOKEN_MAX];
    const char *s = skip_ws(stmt);
    if (!*s || *s == '\'') return;
    if ((toupper((unsigned char)s[0]) == 'R') && (toupper((unsigned char)s[1]) == 'E') &&
        (toupper((unsigned char)s[2]) == 'M')) return;

    if (*s == '?') {
        basic_print_list(skip_ws(s + 1));
        return;
    }

    const char *rest = next_token(s, tok, sizeof tok);

    if (ci_eq(tok, "PRINT")) {
        basic_print_list(skip_ws(rest));
    } else if (ci_eq(tok, "GPIO")) {
        const char *p = skip_ws(rest);
        char sub[8];
        const char *after = next_token(p, sub, sizeof sub);
        if (ci_eq(sub, "READ")) {
            int pin = atoi(skip_ws(after));
            int value = hw_binding_gpio_read(pin);
            char out[48];
            if (value < 0) {
                print_line("GPIO: pin is reserved or invalid");
            } else {
                snprintf(out, sizeof out, "GPIO %d = %d", pin, value);
                print_line(out);
            }
        } else {
            int args[2];
            int count = _hw_args(p, args, 2);
            if (count < 2) {
                print_line("usage: GPIO PIN, VALUE");
            } else if (hw_binding_gpio_write(args[0], args[1]) < 0) {
                print_line("GPIO: pin is reserved or invalid");
            }
        }
    } else if (ci_eq(tok, "PWM")) {
        int args[3];
        int count = _hw_args(rest, args, 3);
        if (count < 3) {
            print_line("usage: PWM PIN, FREQ_HZ, DUTY  (DUTY -1 stops)");
        } else if (hw_binding_pwm(args[0], args[1], args[2]) < 0) {
            print_line("PWM: pin is reserved, or frequency/duty is invalid");
        }
    } else if (ci_eq(tok, "I2CDETECT")) {
        if (hw_binding_i2c_scan() < 0) print_line("I2CDETECT: no I2C bus available");
    } else if (ci_eq(tok, "WAIT") || ci_eq(tok, "SLEEP")) {
        bool ok = false;
        int delay = expr_eval(skip_ws(rest), expr_lookup_basic, &g_basic_env, &ok);
        if (!ok || delay < 0) print_line("usage: WAIT MS");
        else {
            _basic_gfx_flush();
            sys_sleep((uint32_t)delay);
        }
    } else if (ci_eq(tok, "LET")) {
        if (!basic_assign(rest)) print_line("usage: LET A = EXPR");
    } else if (ci_eq(tok, "INPUT")) {
        const char *p = skip_ws(rest);
        if (!isalpha((unsigned char)*p)) {
            print_line("usage: INPUT A");
            return;
        }
        char var = (char)toupper((unsigned char)*p);
        if (var < 'A' || var > 'Z') {
            print_line("usage: INPUT A");
            return;
        }
        char line[64];
        if (app_read_line("? ", line, sizeof line) >= 0)
            g_basic_env.vars[var - 'A'] = atoi(line);
    } else if (ci_eq(tok, "IF")) {
        const char *then = find_word_ci(rest, "THEN");
        if (!then) {
            print_line("usage: IF EXPR THEN STATEMENT");
            return;
        }
        char expr[APP_TOKEN_MAX];
        size_t len = (size_t)(then - rest);
        if (len >= sizeof expr) len = sizeof expr - 1;
        memcpy(expr, rest, len);
        expr[len] = '\0';
        bool ok = false;
        int cond = expr_eval(expr, expr_lookup_basic, &g_basic_env, &ok);
        if (!ok) {
            print_line("BASIC: bad IF expression");
            return;
        }
        /* Reuse the condition buffer for the THEN branch so one IF does not
           need two more APP_TOKEN_MAX frames. ELSE runs when the test fails. */
        strncpy(expr, skip_ws(then + 4), sizeof expr - 1);
        expr[sizeof expr - 1] = '\0';
        char *else_kw = (char *)find_word_ci(expr, "ELSE");
        char *else_stmt = NULL;
        if (else_kw) {
            *else_kw = '\0';
            else_stmt = (char *)skip_ws(else_kw + 4);
        }
        const char *run = cond ? expr : else_stmt;
        if (!run) return;
        run = skip_ws(run);
        if (isdigit((unsigned char)*run)) {
            int line_no = atoi(run);
            int idx = basic_find_line(line_no);
            if (idx >= 0) *pc = idx - 1;
            else print_line("BASIC: line not found");
        } else {
            basic_exec_stmt(run, pc);
        }
    } else if (ci_eq(tok, "FOR")) {
        const char *p = skip_ws(rest);
        if (!isalpha((unsigned char)*p)) {
            print_line("usage: FOR I = START TO END [STEP N]");
            return;
        }
        int var_index = toupper((unsigned char)*p) - 'A';
        while (isalnum((unsigned char)*p) || *p == '_') p++;
        p = skip_ws(p);
        if (*p != '=') {
            print_line("usage: FOR I = START TO END [STEP N]");
            return;
        }
        p++;

        const char *to_kw = find_word_ci(p, "TO");
        if (!to_kw) {
            print_line("usage: FOR I = START TO END [STEP N]");
            return;
        }

        char start_expr[APP_TOKEN_MAX];
        size_t slen = (size_t)(to_kw - p);
        if (slen >= sizeof start_expr) slen = sizeof start_expr - 1;
        memcpy(start_expr, p, slen);
        start_expr[slen] = '\0';

        const char *after_to = skip_ws(to_kw + 2);
        const char *step_kw = find_word_ci(after_to, "STEP");

        char limit_expr[APP_TOKEN_MAX];
        char step_expr[APP_TOKEN_MAX] = "1";
        size_t llen = step_kw ? (size_t)(step_kw - after_to) : strlen(after_to);
        if (llen >= sizeof limit_expr) llen = sizeof limit_expr - 1;
        memcpy(limit_expr, after_to, llen);
        limit_expr[llen] = '\0';

        if (step_kw) {
            strncpy(step_expr, skip_ws(step_kw + 4), sizeof step_expr - 1);
            step_expr[sizeof step_expr - 1] = '\0';
        }

        bool ok1 = false, ok2 = false, ok3 = false;
        int start = expr_eval(start_expr, expr_lookup_basic, &g_basic_env, &ok1);
        int limit = expr_eval(limit_expr, expr_lookup_basic, &g_basic_env, &ok2);
        int step = expr_eval(step_expr, expr_lookup_basic, &g_basic_env, &ok3);
        if (!ok1 || !ok2 || !ok3 || step == 0) {
            print_line("BASIC: bad FOR expression");
            return;
        }
        if (var_index < 0 || var_index >= 26) {
            print_line("BASIC: invalid loop variable");
            return;
        }

        g_basic_env.vars[var_index] = start;

        if ((step > 0 && start > limit) || (step < 0 && start < limit)) {
            int depth = 1;
            for (int i = *pc + 1; i < g_basic_count; i++) {
                char scan[APP_TOKEN_MAX];
                next_token(skip_ws(g_basic_program[i].text), scan, sizeof scan);
                if (ci_eq(scan, "FOR")) depth++;
                else if (ci_eq(scan, "NEXT")) {
                    depth--;
                    if (depth == 0) {
                        *pc = i;
                        return;
                    }
                }
            }
            return;
        }

        if (g_basic_env.loop_top >= BASIC_STACK_MAX) {
            print_line("BASIC: FOR stack full");
            return;
        }
        g_basic_env.loops[g_basic_env.loop_top].var_index = var_index;
        g_basic_env.loops[g_basic_env.loop_top].limit = limit;
        g_basic_env.loops[g_basic_env.loop_top].step = step;
        g_basic_env.loops[g_basic_env.loop_top].for_pc = *pc;
        g_basic_env.loop_top++;
    } else if (ci_eq(tok, "NEXT")) {
        if (g_basic_env.loop_top <= 0) {
            print_line("BASIC: NEXT without FOR");
            return;
        }
        basic_for_t *loop = &g_basic_env.loops[g_basic_env.loop_top - 1];
        const char *p = skip_ws(rest);
        if (*p && isalpha((unsigned char)*p)) {
            int want = toupper((unsigned char)*p) - 'A';
            if (want != loop->var_index) {
                print_line("BASIC: NEXT variable mismatch");
                return;
            }
        }
        g_basic_env.vars[loop->var_index] += loop->step;
        int cur = g_basic_env.vars[loop->var_index];
        if ((loop->step > 0 && cur <= loop->limit) || (loop->step < 0 && cur >= loop->limit)) {
            *pc = loop->for_pc;
        } else {
            g_basic_env.loop_top--;
        }
    } else if (ci_eq(tok, "GOSUB")) {
        int line_no = atoi(skip_ws(rest));
        int idx = basic_find_line(line_no);
        if (idx < 0) {
            print_line("BASIC: line not found");
            return;
        }
        if (g_basic_env.gosub_top >= BASIC_STACK_MAX) {
            print_line("BASIC: GOSUB stack full");
            return;
        }
        g_basic_env.gosub_stack[g_basic_env.gosub_top++] = *pc;
        *pc = idx - 1;
    } else if (ci_eq(tok, "RETURN")) {
        if (g_basic_env.gosub_top <= 0) {
            print_line("BASIC: RETURN without GOSUB");
            return;
        }
        *pc = g_basic_env.gosub_stack[--g_basic_env.gosub_top];
    } else if (ci_eq(tok, "GOTO")) {
        int line_no = atoi(skip_ws(rest));
        int idx = basic_find_line(line_no);
        if (idx >= 0) *pc = idx - 1;
        else print_line("BASIC: line not found");
    } else if (ci_eq(tok, "RANDOMIZE")) {
        const char *seedarg = skip_ws(rest);
        unsigned seed = *seedarg ? (unsigned)atoi(seedarg) : sys_time_ms();
        srand(seed);
        char out[48];
        snprintf(out, sizeof out, "BASIC: seed %u", seed);
        print_line(out);
    } else if (ci_eq(tok, "CLS") || ci_eq(tok, "CLEAR")) {
        if (g_basic_gfx) {
            int args[1];
            int color = 0;
            if (_expr_args(rest, args, 1) == 1) color = args[0] & 0xFF;
            gfx_clear(g_basic_gfx, (uint8_t)color);
            g_basic_gfx_dirty = true;
        } else {
            sys_clear();
        }
    } else if (ci_eq(tok, "GR") || ci_eq(tok, "GFX")) {
        int args[1];
        int size = 160;
        if (_expr_args(rest, args, 1) == 1) size = args[0];
        _basic_gfx_enter(size);
    } else if (ci_eq(tok, "TEXT")) {
        _basic_gfx_exit();
        sys_clear();
    } else if (ci_eq(tok, "PEN")) {
        int args[1];
        if (_expr_args(rest, args, 1) != 1) print_line("usage: PEN COLOR");
        else g_basic_pen = (uint8_t)(args[0] & 0xFF);
    } else if (ci_eq(tok, "COLOR")) {
        int args[4];
        if (_expr_args(rest, args, 4) != 4) print_line("usage: COLOR INDEX, R, G, B");
        else {
            gfx_palette_set((uint8_t)(args[0] & 0xFF), (uint8_t)(args[1] & 0xFF),
                            (uint8_t)(args[2] & 0xFF), (uint8_t)(args[3] & 0xFF));
            if (g_basic_gfx) gfx_invalidate(g_basic_gfx);
        }
    } else if (ci_eq(tok, "SHOW")) {
        _basic_gfx_flush();
    } else if (ci_eq(tok, "PSET")) {
        if (!g_basic_gfx) { print_line("BASIC: run GR first"); return; }
        int args[3];
        int count = _expr_args(rest, args, 3);
        if (count < 2) print_line("usage: PSET X, Y [, COLOR]");
        else {
            int color = count >= 3 ? args[2] : g_basic_pen;
            gfx_pixel(g_basic_gfx, args[0], args[1], (uint8_t)(color & 0xFF));
            g_basic_gfx_dirty = true;
        }
    } else if (ci_eq(tok, "LINE")) {
        if (!g_basic_gfx) { print_line("BASIC: run GR first"); return; }
        int args[5];
        int count = _expr_args(rest, args, 5);
        if (count < 4) print_line("usage: LINE X1, Y1, X2, Y2 [, COLOR]");
        else {
            int color = count >= 5 ? args[4] : g_basic_pen;
            gfx_line(g_basic_gfx, args[0], args[1], args[2], args[3], (uint8_t)(color & 0xFF));
            g_basic_gfx_dirty = true;
        }
    } else if (ci_eq(tok, "RECT") || ci_eq(tok, "FRECT")) {
        if (!g_basic_gfx) { print_line("BASIC: run GR first"); return; }
        int args[5];
        int count = _expr_args(rest, args, 5);
        if (count < 4) {
            char usage[48];
            snprintf(usage, sizeof usage, "usage: %.12s X, Y, W, H [, COLOR]", tok);
            print_line(usage);
        } else {
            int color = count >= 5 ? args[4] : g_basic_pen;
            if (ci_eq(tok, "FRECT"))
                gfx_fill_rect(g_basic_gfx, args[0], args[1], args[2], args[3],
                              (uint8_t)(color & 0xFF));
            else
                gfx_rect(g_basic_gfx, args[0], args[1], args[2], args[3], (uint8_t)(color & 0xFF));
            g_basic_gfx_dirty = true;
        }
    } else if (ci_eq(tok, "CIRCLE") || ci_eq(tok, "FCIRCLE")) {
        if (!g_basic_gfx) { print_line("BASIC: run GR first"); return; }
        int args[4];
        int count = _expr_args(rest, args, 4);
        if (count < 3) {
            char usage[48];
            snprintf(usage, sizeof usage, "usage: %.12s X, Y, R [, COLOR]", tok);
            print_line(usage);
        } else {
            int color = count >= 4 ? args[3] : g_basic_pen;
            if (ci_eq(tok, "FCIRCLE"))
                gfx_fill_circle(g_basic_gfx, args[0], args[1], args[2], (uint8_t)(color & 0xFF));
            else
                gfx_circle(g_basic_gfx, args[0], args[1], args[2], (uint8_t)(color & 0xFF));
            g_basic_gfx_dirty = true;
        }
    } else if (ci_eq(tok, "SOUND")) {
        int args[3];
        int count = _expr_args(rest, args, 3);
        if (count < 2) print_line("usage: SOUND FREQ_HZ, MS [, VOICE]");
        else {
            int voice = count >= 3 ? args[2] : 0;
            audio_note(AUDIO_WAVE_SQUARE, args[0], args[1], 255, 1, 5, voice);
        }
    } else if (ci_eq(tok, "NOISE")) {
        int args[2];
        int count = _expr_args(rest, args, 2);
        if (count < 1) print_line("usage: NOISE MS [, VOICE]");
        else {
            int voice = count >= 2 ? args[1] : 1;
            audio_note(AUDIO_WAVE_NOISE, 440, args[0], 200, 1, 10, voice);
        }
    } else if (ci_eq(tok, "NOSOUND") || ci_eq(tok, "QUIET")) {
        audio_stop();
    } else if (ci_eq(tok, "LIST")) {
        basic_list_program();
    } else if (ci_eq(tok, "NEW")) {
        basic_reset_program();
        memset(&g_basic_env, 0, sizeof g_basic_env);
    } else if (ci_eq(tok, "END") || ci_eq(tok, "STOP")) {
        g_basic_env.stop = true;
    } else if (!basic_assign(s)) {
        print_line("BASIC: unknown statement");
    }
}

static void basic_run_program(void) {
    g_basic_env.stop = false;
    g_basic_env.loop_top = 0;
    g_basic_env.gosub_top = 0;
    for (int pc = 0; pc < g_basic_count && !g_basic_env.stop; pc++) {
        watchdog_update();  /* long BASIC programs must not trigger the WDT */
        int current=g_basic_program[pc].number;
        if(!editor_step((unsigned)current,g_basic_program[pc].text))break;
        basic_exec_stmt(g_basic_program[pc].text, &pc);
        _basic_gfx_flush(); /* one present per program line */
        /* Check for Ctrl+C interrupt */
        int ch = getchar_timeout_us(0);
        if (ch == PICO_ERROR_TIMEOUT) ch = kbd_getc();
        if (ch == 0x03) { /* Ctrl+C */
            char brk[48];
            snprintf(brk, sizeof brk, "BREAK at line %d", current);
            print_line(brk);
            break;
        }
    }
    _basic_gfx_flush();
    /* Returning to the shell: drop the graphics mode and any held notes. */
    _basic_gfx_exit();
    audio_stop();
    sys_clear();
}
void app_basic_source(char *file_buf) {
        bool numbered = false;
        for (char *p = file_buf; *p; p++) {
            if (!isspace((unsigned char)*p)) {
                numbered = isdigit((unsigned char)*p);
                break;
            }
        }

        if (numbered) {
            basic_reset_program();
            char *saveptr = NULL;
            for (char *line = strtok_r(file_buf, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
                while (*line == '\r' || *line == ' ' || *line == '\t') line++;
                if (!isdigit((unsigned char)*line)) continue;
                int number = atoi(line);
                while (isdigit((unsigned char)*line)) line++;
                line = (char *)skip_ws(line);
                rtrim_in_place(line);
                basic_store_line(number, line);
            }
            basic_run_program();
        } else {
            char *saveptr = NULL;
            for (char *line = strtok_r(file_buf, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
                rtrim_in_place(line);
                int dummy_pc = -1;
                unsigned row=1;
                for(char *q=file_buf;q<line;q++) if(!*q || *q=='\n') ++row;
                if(!editor_step(row,line))break;
                basic_exec_stmt(line, &dummy_pc);
                _basic_gfx_flush();
                if (g_basic_env.stop) break;
            }
            g_basic_env.stop = false;
            _basic_gfx_exit();
            audio_stop();
            sys_clear();
        }

}

void app_basic(const char *arg) {
    const char *path = skip_ws(arg);
    if (*path) {
        char file_buf[APP_READ_MAX + 1];
        int n = read_text_file(path, file_buf, sizeof file_buf, "basic");
        if (n < 0) return;

        app_basic_source(file_buf);
        return;
    }

    print_line("Satchel/OS BASIC for PicoCalc");
    print_line("Commands: RUN, LIST, NEW, PRINT, LET, INPUT, IF/THEN, FOR/NEXT,");
    print_line("          GOTO, GOSUB, RETURN, CLS, RANDOMIZE, END, BYE");
    print_line("Graphics: GR [N], TEXT, PSET, LINE, RECT, FRECT, CIRCLE, FCIRCLE,");
    print_line("          COLOR, PEN, SHOW   Sound: SOUND, NOISE, NOSOUND");
    while (1) {
        char line[APP_TOKEN_MAX];
        if (app_read_line("BASIC> ", line, sizeof line) < 0) break;
        rtrim_in_place(line);
        const char *s = skip_ws(line);
        if (!*s) continue;
        if (ci_eq(s, "BYE") || ci_eq(s, "EXIT") || ci_eq(s, "QUIT")) {
            _basic_gfx_exit();
            audio_stop();
            break;
        }
        if (isdigit((unsigned char)*s)) {
            int number = atoi(s);
            while (isdigit((unsigned char)*s)) s++;
            s = skip_ws(s);
            basic_store_line(number, s);
        } else if (ci_eq(s, "RUN")) {
            basic_run_program();
        } else {
            int dummy_pc = -1;
            basic_exec_stmt(s, &dummy_pc);
            _basic_gfx_flush();
            g_basic_env.stop = false;
        }
    }
    /* Leaving the REPL: fall back to text mode. */
    _basic_gfx_exit();
    audio_stop();
}

static void tinyc_print_arg(const char *src) {
    char tmp[APP_TOKEN_MAX];
    tmp[0] = '\0';

    const char *s = skip_ws(src);
    if (*s == '(') {
        s++;
        const char *end = strrchr(s, ')');
        if (end) {
            size_t len = (size_t)(end - s);
            if (len >= sizeof tmp) len = sizeof tmp - 1;
            memcpy(tmp, s, len);
            tmp[len] = '\0';
            s = tmp;
        }
    }

    if (*s == '"') {
        s++;
        while (*s && *s != '"') sys_putchar(*s++);
        sys_putchar('\n');
    } else {
        bool ok = false;
        int v = tinyc_eval(s, &ok);
        if (!ok) tinyc_error("bad expression");
        else {
            char out[48];
            snprintf(out, sizeof out, "%d", v);
            print_line(out);
        }
    }
}

static void tinyc_show_vars(void) {
    bool any = false;
    for (int i = 0; i < TINYC_VAR_MAX; i++) {
        if (!g_tinyc_env.vars[i].used) continue;
        char line[128];
        if (g_tinyc_env.vars[i].is_array) {
            int pos = snprintf(line, sizeof line, "%s[] =", g_tinyc_env.vars[i].name);
            for (int j = 0; j < g_tinyc_env.vars[i].array_len && pos < (int)sizeof line - 8; j++) {
                pos += snprintf(line + pos, sizeof line - pos, " %d", g_tinyc_env.vars[i].array[j]);
            }
        } else {
            snprintf(line, sizeof line, "%s = %d", g_tinyc_env.vars[i].name, g_tinyc_env.vars[i].value);
        }
        print_line(line);
        any = true;
    }
    if (!any) print_line("(no variables)");
}

/* Match the ')' for `open`, ignoring parentheses in strings. */
static char *tinyc_match_paren(char *open) {
    int depth = 0;
    bool quoted = false;
    bool escaped = false;
    for (char *p = open; *p; p++) {
        if (quoted) {
            if (escaped) escaped = false;
            else if (*p == '\\') escaped = true;
            else if (*p == '"') quoted = false;
        } else if (*p == '"') {
            quoted = true;
        } else if (*p == '(') {
            depth++;
        } else if (*p == ')') {
            depth--;
            if (depth == 0) return p;
        }
    }
    return NULL;
}

/* Strip one pair of outer braces, then split the statements inside. */
static int tinyc_block_statements(char *body, char **out, int max) {
    char *s = (char *)skip_ws(body);
    if (*s == '{') {
        char *close = strrchr(s, '}');
        if (!close) {
            tinyc_error("missing '}'");
            return -1;
        }
        *close = '\0';
        s = (char *)skip_ws(s + 1);
    }
    return source_split_statements(s, out, max);
}

/* Execute an if body from a copy: the body may re-run in a loop, so the
   statement text itself must stay intact. */
static void tinyc_exec_block(char *body) {
    char inner[APP_TOKEN_MAX];
    char *s = (char *)skip_ws(body);
    if (*s == '{') {
        char *close = strrchr(s, '}');
        if (!close) {
            tinyc_error("missing '}'");
            return;
        }
        size_t len = (size_t)(close - (s + 1));
        if (len >= sizeof inner) {
            tinyc_error("block too large");
            return;
        }
        memcpy(inner, s + 1, len);
        inner[len] = '\0';
    } else {
        size_t len = strlen(s);
        if (len >= sizeof inner) {
            tinyc_error("statement too long");
            return;
        }
        memcpy(inner, s, len + 1);
    }
    tinyc_exec_line(inner);
}

/* Parse a variable or array element, including an index expression. */
static bool tinyc_lvalue(const char *s, char *out, size_t cap, const char **rest) {
    size_t n = 0;
    if (!s || (!isalpha((unsigned char)*s) && *s != '_')) return false;
    while (isalnum((unsigned char)*s) || *s == '_') {
        if (n + 1 >= cap) return false;
        out[n++] = *s++;
    }
    if (*s == '[') {
        if (n + 1 >= cap) return false;
        out[n++] = *s++;
        while (*s && *s != ']') {
            if (n + 1 >= cap) return false;
            out[n++] = *s++;
        }
        if (*s != ']' || n + 1 >= cap) return false;
        out[n++] = *s++;
    }
    out[n] = '\0';
    if (rest) *rest = s;
    return true;
}

static void tinyc_exec_stmt(char *stmt) {
    char name[16];
    char *s = stmt;
    while (*s && isspace((unsigned char)*s)) s++;
    rtrim_in_place(s);
    size_t len = strlen(s);
    if (len > 0 && s[len - 1] == ';') s[len - 1] = '\0';
    s = (char *)skip_ws(s);
    if (!*s || (s[0] == '/' && s[1] == '/')) return;

    if (ci_eq(s, "help")) {
        print_line("TinyC: int x = 1; x = x + 1; print(x); if (x > 0) print(x);");
        print_line("       Separate statements with ';'. Ctrl-C interrupts a loop.");
        print_line("       while (x > 0) x = x - 1; for (i = 0; i < 3; i = i + 1) print(i);");
        print_line("       break; continue; int arr[4]; arr[0] = 42; print(arr[0]);");
        print_line("       vars; clear; exit;");
        return;
    }
    if (ci_eq(s, "vars")) {
        tinyc_show_vars();
        return;
    }
    if (ci_eq(s, "clear")) {
        memset(&g_tinyc_env, 0, sizeof g_tinyc_env);
        print_line("TinyC: state cleared");
        return;
    }
    if (ci_eq(s, "exit") || ci_eq(s, "quit") || ci_eq(s, "return")) {
        g_tinyc_env.stop = true;
        return;
    }
    if (strncmp(s, "print", 5) == 0 && !isalnum((unsigned char)s[5]) && s[5] != '_') {
        tinyc_print_arg(s + 5);
        return;
    }
    if (strncmp(s, "puts", 4) == 0 && !isalnum((unsigned char)s[4]) && s[4] != '_') {
        tinyc_print_arg(s + 4);
        return;
    }
    if (strncmp(s, "if", 2) == 0 && isspace((unsigned char)s[2])) {
        char *open = strchr(s, '(');
        char *close = tinyc_match_paren(open);
        if (!open || !close || close <= open) {
            tinyc_error("usage: if (expr) statement");
            return;
        }
        char expr[APP_TOKEN_MAX];
        size_t elen = (size_t)(close - open - 1);
        if (elen >= sizeof expr) elen = sizeof expr - 1;
        memcpy(expr, open + 1, elen);
        expr[elen] = '\0';
        bool ok = false;
        int cond = tinyc_eval(expr, &ok);
        if (!ok) {
            tinyc_error("bad if condition");
            return;
        }
        if (cond) {
            char *body = (char *)skip_ws(close + 1);
            if (*body) tinyc_exec_block(body);
        }
        return;
    }
    if (strncmp(s, "while", 5) == 0 && isspace((unsigned char)s[5])) {
        char *open = strchr(s, '(');
        char *close = tinyc_match_paren(open);
        if (!open || !close || close <= open) {
            tinyc_error("usage: while (expr) statement");
            return;
        }
        char expr[APP_TOKEN_MAX];
        char body[APP_TOKEN_MAX];
        char *stmts[TINYC_LINE_STMTS];
        size_t elen = (size_t)(close - open - 1);
        if (elen >= sizeof expr) elen = sizeof expr - 1;
        memcpy(expr, open + 1, elen);
        expr[elen] = '\0';
        strncpy(body, skip_ws(close + 1), sizeof body - 1);
        body[sizeof body - 1] = '\0';
        int nstmt = tinyc_block_statements(body, stmts, TINYC_LINE_STMTS);
        if (nstmt < 0) return;
        for (int guard = 0;; guard++) {
            if (guard >= 1024) {
                tinyc_error("loop limit reached (1024 iterations)");
                break;
            }
            if (tinyc_interrupt()) {
                sys_clear_interrupt();
                tinyc_error("interrupted");
                g_tinyc_env.stop = true;
                break;
            }
            bool ok = false;
            int cond = tinyc_eval(expr, &ok);
            if (!ok || !cond || g_tinyc_env.stop) break;
            for (int k = 0; k < nstmt; k++) {
                tinyc_exec_stmt(stmts[k]);
                if (g_tinyc_env.stop || g_tinyc_env.brk || g_tinyc_env.cont) break;
            }
            if (g_tinyc_env.brk) {
                g_tinyc_env.brk = false;
                break;
            }
            g_tinyc_env.cont = false;
        }
        return;
    }

    if (strncmp(s, "for", 3) == 0 && isspace((unsigned char)s[3])) {
        char *open = strchr(s, '(');
        char *close = tinyc_match_paren(open);
        if (!open || !close || close <= open) {
            tinyc_error("usage: for (init; cond; step) statement");
            return;
        }
        char inner[APP_TOKEN_MAX];
        size_t ilen = (size_t)(close - open - 1);
        if (ilen >= sizeof inner) ilen = sizeof inner - 1;
        memcpy(inner, open + 1, ilen);
        inner[ilen] = '\0';

        char *semi1 = strchr(inner, ';');
        char *semi2 = semi1 ? strchr(semi1 + 1, ';') : NULL;
        if (!semi1 || !semi2) {
            tinyc_error("usage: for (init; cond; step) statement");
            return;
        }
        *semi1 = '\0';
        *semi2 = '\0';

        char *init = (char *)skip_ws(inner);
        const char *cond = skip_ws(semi1 + 1);
        char *step = (char *)skip_ws(semi2 + 1);
        char *body = (char *)skip_ws(close + 1);

        char *stmts[TINYC_LINE_STMTS];
        int nstmt = tinyc_block_statements(body, stmts, TINYC_LINE_STMTS);
        if (nstmt < 0) return;
        if (*init) tinyc_exec_stmt(init);
        for (int guard = 0;; guard++) {
            if (guard >= 1024) {
                tinyc_error("loop limit reached (1024 iterations)");
                break;
            }
            if (tinyc_interrupt()) {
                sys_clear_interrupt();
                tinyc_error("interrupted");
                g_tinyc_env.stop = true;
                break;
            }
            if (*cond) {
                bool ok = false;
                int c = tinyc_eval(cond, &ok);
                if (!ok) {
                    tinyc_error("bad for condition");
                    return;
                }
                if (!c) break;
            }
            for (int k = 0; k < nstmt; k++) {
                tinyc_exec_stmt(stmts[k]);
                if (g_tinyc_env.stop || g_tinyc_env.brk || g_tinyc_env.cont) break;
            }
            if (g_tinyc_env.stop) break;
            if (g_tinyc_env.brk) {
                g_tinyc_env.brk = false;
                break;
            }
            g_tinyc_env.cont = false;
            if (*step) tinyc_exec_stmt(step);
        }
        return;
    }
    if (ci_eq(s, "break")) {
        g_tinyc_env.brk = true;
        return;
    }
    if (ci_eq(s, "continue")) {
        g_tinyc_env.cont = true;
        return;
    }
    if (strncmp(s, "int", 3) == 0 && isspace((unsigned char)s[3])) {
        s = (char *)skip_ws(s + 3);
        const char *rest = NULL;
        if (!tinyc_lvalue(s, name, sizeof name, &rest)) {
            tinyc_error("expected variable name");
            return;
        }
        s = (char *)skip_ws(rest);
        int value = 0;
        if (*s == '=') {
            bool ok = false;
            value = tinyc_eval(s + 1, &ok);
            if (!ok) {
                tinyc_error("bad initializer");
                return;
            }
        }
        tinyc_set_var(&g_tinyc_env, name, value);
        return;
    }

    const char *rest = NULL;
    if (tinyc_lvalue(s, name, sizeof name, &rest)) {
        const char *p = skip_ws(rest);
        if (*p == '=' && p[1] != '=') {
            bool ok = false;
            int value = tinyc_eval(p + 1, &ok);
            if (!ok) {
                tinyc_error("bad assignment");
                return;
            }
            tinyc_set_var(&g_tinyc_env, name, value);
            return;
        }
    }

    tinyc_error("unknown statement");
}

/* Ctrl-C from the console or keypad. Applications run without the shell's
   line reader, so long loops must poll for the interrupt themselves. */
static bool tinyc_interrupt(void) {
    if (sys_interrupted()) return true;
    int ch = getchar_timeout_us(0);
    if (ch == PICO_ERROR_TIMEOUT) ch = kbd_getc();
    return ch == 0x03;
}

static void tinyc_exec_line(char *line) {
    char *statements[TINYC_LINE_STMTS];
    int count = source_split_statements(line, statements, TINYC_LINE_STMTS);
    if (count < 0) {
        tinyc_error("too many statements on one line");
        return;
    }
    for (int i = 0; i < count; i++) {
        tinyc_exec_stmt(statements[i]);
        if (g_tinyc_env.stop || g_tinyc_env.brk || g_tinyc_env.cont) break;
    }
}

/* Execute NUL-terminated Tiny C source. The buffer is modified in place:
   strtok_r() replaces line breaks with terminators while parsing. Shared by
   `tcc FILE` and the editor's run command so unsaved buffers execute the
   same way as files. */
void app_tinyc_source(char *source) {
    if (!source) return;
    g_tinyc_env.stop = false;
    char *saveptr = NULL;
    int line_no = 1;
    char *line_start=source;
    int block_depth = 0;
    size_t block_len = 0;
    int block_start = 0;
    for (char *line = strtok_r(source, "\n", &saveptr); line;
         line = strtok_r(NULL, "\n", &saveptr)) {
        /* strtok_r skips empty lines. Count separators before trimming. */
        while(line_start<line) if(*line_start++=='\n') ++line_no;
        int physical_line=line_no;
        line_start=line+strlen(line);
        if(saveptr && saveptr>line_start){ ++line_no; line_start=saveptr; }
        rtrim_in_place(line);
        if (tinyc_interrupt()) {
            sys_clear_interrupt();
            tinyc_error("interrupted");
            break;
        }
        int delta = tinyc_brace_delta(line);
        if (block_depth == 0 && delta == 0) {
            g_tinyc_line = physical_line;
            if(!editor_step((unsigned)physical_line,line))break;
            tinyc_exec_line(line);
        } else {
            if (block_len == 0) block_start = physical_line;
            size_t need = strlen(line);
            if (block_len + need + 2 > sizeof g_tinyc_block) {
                tinyc_error("block too large");
                block_depth = 0;
                block_len = 0;
                continue;
            }
            if (block_len) g_tinyc_block[block_len++] = ' ';
            memcpy(g_tinyc_block + block_len, line, need);
            block_len += need;
            g_tinyc_block[block_len] = '\0';
            block_depth += delta;
            if (block_depth < 0) {
                tinyc_error("unexpected '}'");
                block_depth = 0;
                block_len = 0;
            } else if (block_depth == 0) {
                g_tinyc_line = block_start;
                if(!editor_step((unsigned)block_start,g_tinyc_block)){block_len=0;break;}
                tinyc_exec_line(g_tinyc_block);
                block_len = 0;
            }
        }
        if (g_tinyc_env.stop) break;
    }
    if (block_len || block_depth) tinyc_error("missing '}'");
    g_tinyc_line = 0;
    g_tinyc_env.stop = false;
}

void app_tinyc(const char *arg) {
    const char *path = skip_ws(arg);
    g_tinyc_env.stop = false;

    if (*path) {
        char file_buf[APP_READ_MAX + 1];
        int n = read_text_file(path, file_buf, sizeof file_buf, "tcc");
        if (n < 0) return;
        app_tinyc_source(file_buf);
        return;
    }

    print_line("Satchel/OS Tiny C for PicoCalc");
    print_line("Type help for syntax, vars to inspect state, clear to reset, and exit to leave.");
    while (!g_tinyc_env.stop) {
        char line[APP_TOKEN_MAX];
        if (app_read_line("TinyC> ", line, sizeof line) < 0) break;
        tinyc_exec_line(line);
    }
    g_tinyc_env.stop = false;
}

void app_script(const char *arg) {
    const char *path = skip_ws(arg);
    if (!*path) {
        print_line("usage: script FILE");
        return;
    }
    (void)shell_run_script(path, false);
}
