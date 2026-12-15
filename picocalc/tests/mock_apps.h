#pragma once
/*
 * mock_apps.h — host-test doubles for the application layer.
 *
 * Provides the shell helpers and hardware-free dependencies used by
 * app_productivity.c so organizer commands can be exercised end-to-end
 * against the in-memory FAT card.
 */
#include <stdbool.h>
#include <stddef.h>

void mock_apps_reset(void);
void mock_apps_edit_text(bool enabled);
const char *mock_apps_edited_path(void);
const char *mock_apps_output(void);
const char *mock_apps_last_line(void);
void mock_apps_set_today(int year, int month, int day);

/* Queue keys consumed by sys_getchar()/kbd_getc(). */
void mock_apps_push_key(int key);
int mock_apps_pending_keys(void);

/* Queue lines returned by app_read_line(); an empty queue returns -1 so a
   missing script cannot hang a test. */
void mock_apps_push_line(const char *line);

/* Last command recorded by the app_run() double. */
const char *mock_apps_last_command(void);

/* Append raw console output (sys_putchar/sys_print). */
void mock_apps_putc(char c);
