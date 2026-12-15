// SPDX-License-Identifier: GPL-3.0-only
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "fat.h"
#ifndef MEDIA_TEST
#include "audio.h"
#include "lcd.h"
#include "kbd.h"
#include "ui/ui.h"
#include "pico/stdlib.h"
#include "hardware/watchdog.h"
#endif
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD
#define MINIMP3_ONLY_MP3
#include "minimp3.h"
#include "tjpgd.h"

static bool exit_requested, audio_active;
static bool control(void) {
    bool hold = false;
    do {
        watchdog_update();
        int ch = getchar_timeout_us(0);
        if (ch < 0) ch = kbd_getc();
        if (ch == 27 || ch == 3 || ch == 24 || ch == 'q') exit_requested = true;
        if (ch == ' ') {
            hold = !hold;
            if (audio_active) audio_stream_pause(hold);
            ui_footer(hold ? "Space resume   Esc stop" : "Space pause   Esc stop");
        }
        if (hold) sleep_ms(10);
    } while (hold && !exit_requested);
    return !exit_requested;
}

typedef struct {
    mp3dec_t decoder;
    mp3dec_scratch_t scratchpad;
    int16_t samples[MINIMP3_MAX_SAMPLES_PER_FRAME];
    uint8_t input[4096], ring[STREAM_CAPACITY];
} music_t;

static bool music(fat_file_t *file, music_t *m) {
    unsigned used = 0, phase = 0, frames = 0;
    mp3dec_init(&m->decoder);
    if (!audio_stream_start(m->ring)) return false;
    audio_active = true;
    while (control()) {
        unsigned need = sizeof m->input - used;
        uint32_t left = file->size - file->cur_offset;
        if (need > left) need = left;
        if (need && fat_read(file, m->input + used, need) != (int32_t)need) return false;
        used += need;
        if (!used) break;
        mp3dec_frame_info_t info = {0};
        int n = mp3dec_decode_frame(&m->decoder, m->input, (int)used, m->samples, &info,
                                    &m->scratchpad);
        if (info.frame_bytes <= 0 || (unsigned)info.frame_bytes > used) return false;
        unsigned take = (unsigned)info.frame_bytes;
        if (!n && take == used && file->cur_offset < file->size)
            take = used > 1536 ? used - 1536 : used;
        used -= take;
        memmove(m->input, m->input + take, used);
        if (!n) continue;
        if (info.layer != 3 || n > 1152 || info.channels < 1 || info.channels > 2 ||
            info.hz < 8000 || info.hz > 48000)
            return false;
        ++frames;
        for (int i = 0; i < n; i++) {
            int value = m->samples[i * info.channels];
            if (info.channels == 2) value = (value + m->samples[i * 2 + 1]) / 2;
            phase += 16000;
            while (phase >= (unsigned)info.hz) {
                phase -= (unsigned)info.hz;
                while (!audio_stream_push((uint8_t)(128 + value / 512))) {
                    if (!control()) return false;
                    sleep_ms(1);
                }
            }
        }
    }
    while (!audio_stream_empty() && control())
        sleep_ms(1);
    return frames != 0;
}

typedef struct {
    fat_file_t *file;
    uint32_t left;
    uint32_t pool[1152];
    JDEC jpeg;
} video_t;
static size_t input(JDEC *j, uint8_t *out, size_t len) {
    video_t *v = j->device;
    uint8_t discard[128];
    if (len > v->left) len = v->left;
    size_t done = 0;
    while (done < len) {
        size_t n = len - done;
        if (!out && n > sizeof discard) n = sizeof discard;
        if (fat_read(v->file, out ? out + done : discard, n) != (int32_t)n) return 0;
        done += n;
        v->left -= n;
    }
    return done;
}
static int tile(JDEC *j, void *pixels, JRECT *r) {
    (void)j;
    if (r->right >= 160 || r->bottom >= 120 || r->left > r->right || r->top > r->bottom) return 0;
    unsigned w = r->right - r->left + 1;
    for (unsigned y = r->top; y <= r->bottom; y++)
        lcd_blit_row(80 + r->left, 60 + y, w, (uint8_t *)pixels + 3 * w * (y - r->top));
    return 1;
}
static bool movie(fat_file_t *file, video_t *v) {
    v->file = file;
    unsigned frames = 0, late = 0;
    while (file->cur_offset < file->size && control()) {
        uint32_t start = to_ms_since_boot(get_absolute_time());
        uint8_t hdr[4];
        if (fat_read(file, hdr, 4) != 4 || hdr[2] || hdr[3]) return false;
        v->left = hdr[0] + 256u * hdr[1];
        if (!v->left || v->left > file->size - file->cur_offset) return false;
        JDEC *j = &v->jpeg;
        if (jd_prepare(j, input, v->pool, sizeof v->pool, v) != JDR_OK || j->width != 160 ||
            j->height != 120 || jd_decomp(j, tile, 0) != JDR_OK)
            return false;
        if (v->left && input(j, NULL, v->left) == 0) return false;
        ++frames;
        if (to_ms_since_boot(get_absolute_time()) - start > 100) ++late;
        while (to_ms_since_boot(get_absolute_time()) - start < 100 && control())
            sleep_ms(1);
    }
    printf("Frames %u late %u\n", frames, late);
    return frames != 0;
}
void media_play(fat_file_t *file, bool mp3) {
    void *work = calloc(1, mp3 ? sizeof(music_t) : sizeof(video_t));
    if (!work) {
        ui_error("media", "Insufficient memory");
        return;
    }
    exit_requested = audio_active = false;
    bool old = ui_fullscreen();
    ui_set_fullscreen(true);
    ui_clear();
    ui_header("Satchel Media", mp3 ? "MP3" : "MJPEG");
    ui_footer("Space pause   Esc stop");
    bool ok = mp3 ? music(file, work) : movie(file, work);
    if (audio_active) printf("Missing samples %lu\n", (unsigned long)audio_stream_stop());
    free(work);
    ui_clear();
    ui_set_fullscreen(old);
    if (!ok && !exit_requested) ui_error("media", "Check SD or file format");
}
