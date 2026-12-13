/* Exercise the actual firmware prompt reader with mocked console and keypad. */
#include "test_util.h"

#include <assert.h>
#include <stdbool.h>

static const char *input;
static char output[512];
static size_t output_len;
static bool use_keypad;

static void sys_putchar(char c) {
    assert(output_len + 1 < sizeof output);
    output[output_len++] = c;
    output[output_len] = 0;
}
static void sys_print(const char *s) {
    while (*s)
        sys_putchar(*s++);
}
static void watchdog_update(void) {}
static int read_byte(void) {
    assert(*input);
    return (unsigned char)*input++;
}
static int getchar_timeout_us(int us) {
    (void)us;
    return use_keypad ? -1 : read_byte();
}
static int kbd_getc(void) {
    return use_keypad ? read_byte() : -1;
}
static void sleep_ms(int ms) {
    (void)ms;
}

#include "net_readline_impl.h"

static void reset(const char *s, bool keypad) {
    input = s;
    output_len = 0;
    output[0] = 0;
    use_keypad = keypad;
}

void test_net_readline(void) {
    char b[5];
    reset("abcd\nxy\n", false);
    CHECK_EQ(_net_readline("SSID: ", b, sizeof b, false), 4);
    CHECK_STR_EQ(b, "abcd");
    CHECK_EQ(_net_readline("Password: ", b, sizeof b, true), 2);
    CHECK_STR_EQ(b, "xy");
    CHECK(strstr(output, "Password: **\n") != NULL);
    CHECK(strstr(output, "xy") == NULL);

    reset("abcde\nnext\n", false);
    CHECK_EQ(_net_readline("SSID: ", b, sizeof b, false), -1);
    CHECK(strstr(output, "Input too long") != NULL);
    CHECK_EQ(_net_readline("Next: ", b, sizeof b, false), 4);
    CHECK_STR_EQ(b, "next");

    reset("ab\bcd\r", true);
    CHECK_EQ(_net_readline("Edit: ", b, sizeof b, false), 3);
    CHECK_STR_EQ(b, "acd");

    reset("a\003", false);
    CHECK_EQ(_net_readline("Cancel: ", b, sizeof b, true), -1);

    reset("\n", true);
    CHECK_EQ(_net_readline("Empty: ", b, sizeof b, true), 0);
    CHECK_STR_EQ(b, "");

    reset("abcdX\n", false);
    CHECK_EQ(_net_readline("Password: ", b, sizeof b, true), -1);
    CHECK(strstr(output, "abcdX") == NULL);
    CHECK(strstr(output, "****") != NULL);
}
