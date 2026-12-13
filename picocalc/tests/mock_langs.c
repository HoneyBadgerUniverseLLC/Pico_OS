/*
 * mock_langs.c — host doubles for the BASIC/Tiny C module so the Tiny C
 * interpreter can be exercised without hardware.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "apps/app_internal.h"
#include "audio.h"
#include "core/gfx.h"
#include "core/legacy_text.h"
#include "core/path_util.h"
#include "gfx_lcd.h"
#include "lcd.h"
#include "mock_apps.h"
#include "shell.h"
#include "syscall.h"

volatile bool _sys_interrupted = false;

int sys_console_write_char(char c) {
    mock_apps_putc(c);
    return 1;
}

bool shell_run_script(const char *path, bool quiet) {
    (void)path;
    (void)quiet;
    return false;
}

int app_read_line(const char *prompt, char *buf, size_t size) {
    (void)prompt;
    if (size) buf[0] = '\0';
    return -1;
}

int read_text_file(const char *path, char *buf, size_t cap, const char *label) {
    (void)label;
    if (!buf || cap == 0) return -1;
    char abs[APP_TOKEN_MAX];
    path_make_abs(_sys_cwd, path, abs, sizeof abs);
    return legacy_text_read(abs, buf, cap);
}

void lcd_cls(uint32_t bg) {
    (void)bg;
}

void audio_note(audio_wave_t wave, int freq_hz, int duration_ms, int volume, int attack_ms,
                int release_ms, int voice) {
    (void)wave;
    (void)freq_hz;
    (void)duration_ms;
    (void)volume;
    (void)attack_ms;
    (void)release_ms;
    (void)voice;
}

void audio_stop(void) {}

void gfx_present_lcd(const gfx_surface_t *surface, int32_t x, int32_t y) {
    (void)surface;
    (void)x;
    (void)y;
}
void gfx_present_lcd_dirty(const gfx_surface_t *surface, int32_t x, int32_t y) {
    (void)surface;
    (void)x;
    (void)y;
}
void gfx_present_lcd_full(const gfx_surface_t *surface, int32_t x, int32_t y) {
    (void)surface;
    (void)x;
    (void)y;
}

int hw_binding_gpio_read(int pin) {
    (void)pin;
    return 0;
}
int hw_binding_gpio_write(int pin, int value) {
    (void)pin;
    (void)value;
    return 0;
}
int hw_binding_pwm(int pin, int freq_hz, int duty) {
    (void)pin;
    (void)freq_hz;
    (void)duty;
    return 0;
}
int hw_binding_i2c_scan(void) {
    return 0;
}
int hw_binding_xfer(int sending, const char *path, int ymodem) {
    (void)sending;
    (void)path;
    (void)ymodem;
    return 0;
}

void core1_metrics_add_idle(uint32_t microseconds) {
    (void)microseconds;
}
