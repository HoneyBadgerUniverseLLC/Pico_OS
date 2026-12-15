// SPDX-License-Identifier: GPL-3.0-only
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "fat.h"
static FILE *fp;
static unsigned pixels, samples, errors, ticks, calls;
static bool fail, stop;
#define STREAM_CAPACITY 4096
#define watchdog_update() ((void)0)
#define sleep_ms(n) (ticks += (n))
#define to_ms_since_boot(x) ticks
#define ui_header(a, b) ((void)0)
#define ui_footer(a) ((void)0)
#define ui_clear() ((void)0)
#define ui_fullscreen() false
#define ui_set_fullscreen(a) ((void)(a))
#define ui_error(a, b) (++errors)
#define audio_stream_start(a) true
#define audio_stream_pause(a) ((void)0)
#define audio_stream_empty() true
#define audio_stream_stop() 0
#define kbd_getc() (-1)
static int getchar_timeout_us(int t) {
    return stop ? 27 : -1;
}
static bool audio_stream_push(uint8_t value) {
    samples++;
    return true;
}
static void lcd_blit_row(unsigned x, unsigned y, unsigned n, const uint8_t *rgb) {
    assert(x >= 80 && x + n <= 240 && y >= 60 && y < 180);
    pixels += n;
    volatile uint8_t last = rgb[n * 3 - 1];
    (void)last;
}
int32_t fat_read(fat_file_t *f, void *buf, uint32_t n) {
    if (fail && ++calls >= 1) return -1;
    if (n > f->size - f->cur_offset) return -1;
    int32_t count = (int32_t)fread(buf, 1, n, fp);
    f->cur_offset += count;
    return count;
}
static void lcd_blit_region(unsigned x, unsigned y, unsigned w, unsigned h,
                            void (*row)(uint16_t, uint8_t *, void *), void *ctx) {
    uint8_t buffer[480];
    for (unsigned i = 0; i < h; i++) {
        row(y + i, buffer, ctx);
        lcd_blit_row(x, y + i, w, buffer);
    }
}
#define MEDIA_TEST
#include "player.c"
int main(int argc, char **argv) {
    assert(argc == 3);
    for (int i = 1; i <= 2; i++) {
        fp = fopen(argv[i], "rb");
        assert(fp);
        fseek(fp, 0, SEEK_END);
        uint32_t n = ftell(fp);
        for (int j = 0; j < 4; j++) {
            rewind(fp);
            fail = j == 2;
            stop = j == 3;
            calls = errors = pixels = samples = ticks = 0;
            fat_file_t f = {.size = j == 1 ? 3 : n};
            media_play(&f, i == 1);
            assert(errors == (j == 1 || j == 2));
            if (!j && i == 1) assert(samples >= 15000 && samples <= 18000);
            if (!j && i == 2) assert(pixels == 160 * 120 * 10);
            if (stop) assert(!f.cur_offset);
        }
        fclose(fp);
    }
    puts("PASS audio, video, truncated input, read failure and cancellation");
}
