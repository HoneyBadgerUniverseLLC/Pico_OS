/*
 * console.c — blocking line input shared by apps and the HAL.
 */

#include "console.h"
#include "core/workspace.h"

clipboard_t system_clip;

#include <ctype.h>
#include <string.h>
void (*console_editor_idle)(void);

#include "syscall.h"

int console_read_line(const char *prompt, char *buf, size_t size) {
    size_t idx = 0;
    if (prompt) sys_print(prompt);
    while (1) {
        int ch;
        if (console_editor_idle && prompt && !strcmp(prompt, "edit> ")) {
            do {
                watchdog_update();
                ch = getchar_timeout_us(0);
                if (ch < 0) ch = kbd_getc();
                if (ch < 0) ch = kbd_get_repeat();
                if (ch < 0) {
                    console_editor_idle();
                    sleep_ms(1);
                }
            } while (ch < 0);
        } else
            ch = sys_getchar();
        if (ch == '\r' || ch == '\n') {
            sys_putchar('\n');
            break;
        }
        if ((ch == 0x08 || ch == 0x7F) && idx > 0) {
            idx--;
            sys_print("\b \b");
            continue;
        }
        if (ch == 0x03) {
            sys_putchar('\n');
            if (size) buf[0] = '\0';
            return -1;
        }
        if (ch == 22) {
            if (clip_insert(&system_clip, buf, size, idx, idx)) {
                sys_print(buf + idx);
                idx += system_clip.len;
            }
            continue;
        }
        if (isprint((unsigned char)ch) && idx + 1 < size) {
            buf[idx++] = (char)ch;
            sys_putchar((char)ch);
        }
    }
    if (size) buf[idx] = '\0';
    return (int)idx;
}
