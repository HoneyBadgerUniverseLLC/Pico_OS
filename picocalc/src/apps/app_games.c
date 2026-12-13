/*
 * apps/app_games.c — Games and toys.
 */
#include "apps.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/app_internal.h"
#include "core/legacy_text.h"
#include "core/sprite.h"
#include "kbd.h"
#include "lcd.h"
#include "syscall.h"
#include "ui/ui.h"

#define SPRITE_FILE      "/SPRITE.TXT"
#define SNAKE_W          16
#define SNAKE_H          10
#define SNAKE_MAX_CELLS  (SNAKE_W * SNAKE_H)

static uint32_t games_rand_u32(void) {
    static uint32_t state = 0xA5A5F00Du;
    state ^= (uint32_t)sys_time_ms() + 0x9E3779B9u;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

void app_dice(const char *arg) {
    char count_tok[16];
    char sides_tok[16];
    const char *s = next_token(arg, count_tok, sizeof count_tok);
    next_token(s, sides_tok, sizeof sides_tok);

    int count = *count_tok ? atoi(count_tok) : 1;
    int sides = *sides_tok ? atoi(sides_tok) : 6;
    if (count < 1 || count > 20 || sides < 2 || sides > 1000) {
        print_line("usage: dice [COUNT] [SIDES]");
        return;
    }

    int total = 0;
    for (int i = 0; i < count; i++) {
        int roll = (int)(games_rand_u32() % (uint32_t)sides) + 1;
        char out[64];
        snprintf(out, sizeof out, "roll %d: %d", i + 1, roll);
        print_line(out);
        total += roll;
    }
    if (count > 1) {
        char out[64];
        snprintf(out, sizeof out, "total: %d", total);
        print_line(out);
    }
}

void app_coin(const char *arg) {
    char count_tok[16];
    next_token(arg, count_tok, sizeof count_tok);
    int count = *count_tok ? atoi(count_tok) : 1;
    if (count < 1 || count > 32) {
        print_line("usage: coin [COUNT]");
        return;
    }

    int heads = 0;
    for (int i = 0; i < count; i++) {
        bool is_heads = (games_rand_u32() & 1u) != 0;
        if (is_heads) heads++;
        print_line(is_heads ? "HEADS" : "TAILS");
    }
    if (count > 1) {
        char out[64];
        snprintf(out, sizeof out, "heads: %d  tails: %d", heads, count - heads);
        print_line(out);
    }
}

void app_guess(const char *arg) {
    (void)arg;
    int target = (int)(games_rand_u32() % 100u) + 1;
    int turns = 0;
    print_line("Guess a number from 1 to 100. Type q to quit.");

    while (1) {
        char line[32];
        if (app_read_line("guess> ", line, sizeof line) < 0) break;
        rtrim_in_place(line);
        if (ci_eq(line, "q") || ci_eq(line, "quit") || ci_eq(line, "exit")) break;

        int guess = atoi(line);
        if (guess < 1 || guess > 100) {
            print_line("Enter a number from 1 to 100.");
            continue;
        }

        turns++;
        if (guess < target) print_line("Too low");
        else if (guess > target) print_line("Too high");
        else {
            char out[64];
            snprintf(out, sizeof out, "Correct in %d turns", turns);
            print_line(out);
            return;
        }
    }
}

static void snake_spawn_food(int *food_x, int *food_y, const int *sx, const int *sy, int len) {
    while (1) {
        int x = (int)(games_rand_u32() % (uint32_t)SNAKE_W);
        int y = (int)(games_rand_u32() % (uint32_t)SNAKE_H);
        bool clash = false;
        for (int i = 0; i < len; i++) {
            if (sx[i] == x && sy[i] == y) {
                clash = true;
                break;
            }
        }
        if (!clash) {
            *food_x = x;
            *food_y = y;
            return;
        }
    }
}

static void snake_render(const int *sx, const int *sy, int len, int food_x, int food_y, int score) {
    sys_clear();
    char out[64];
    snprintf(out, sizeof out, "Snake score: %d", score);
    print_line(out);
    print_line("Use w/a/s/d to move, q to quit");

    for (int y = -1; y <= SNAKE_H; y++) {
        char line[64];
        int pos = 0;
        for (int x = -1; x <= SNAKE_W; x++) {
            char ch = ' ';
            if (y < 0 || y >= SNAKE_H || x < 0 || x >= SNAKE_W) {
                ch = '#';
            } else if (x == food_x && y == food_y) {
                ch = '*';
            }
            for (int i = 0; i < len && x >= 0 && y >= 0 && x < SNAKE_W && y < SNAKE_H; i++) {
                if (sx[i] == x && sy[i] == y) {
                    ch = (i == 0) ? '@' : 'o';
                    break;
                }
            }
            if (pos + 1 < (int)sizeof line) line[pos++] = ch;
        }
        line[pos] = '\0';
        print_line(line);
    }
}

void app_snake(const char *arg) {
    (void)arg;
    int sx[SNAKE_MAX_CELLS];
    int sy[SNAKE_MAX_CELLS];
    int len = 3;
    int dx = 1, dy = 0;
    int food_x = 0, food_y = 0;
    int score = 0;
    uint32_t speed_ms = 200; /* ms per tick — gets faster */

    /* Load persistent high score */
    int hi_score = 0;
    {
        char hbuf[32];
        int hn = sys_fread("/HISCORE.TXT", hbuf, sizeof hbuf - 1);
        if (hn > 0) { hbuf[hn] = '\0'; hi_score = atoi(hbuf); }
    }

    sx[0] = 4; sy[0] = 4;
    sx[1] = 3; sy[1] = 4;
    sx[2] = 2; sy[2] = 4;
    snake_spawn_food(&food_x, &food_y, sx, sy, len);
    if (hi_score > 0) {
        char hmsg[48];
        snprintf(hmsg, sizeof hmsg, "High score: %d", hi_score);
        print_line(hmsg);
    }

    while (1) {
        snake_render(sx, sy, len, food_x, food_y, score);

        /* Real-time: poll for input during the tick interval */
        uint32_t start = sys_time_ms();
        int last_dir = -1;
        while (sys_time_ms() - start < speed_ms) {
            watchdog_update();
            int ch = getchar_timeout_us(0);
            if (ch == PICO_ERROR_TIMEOUT) ch = kbd_getc();
            if (ch == 'q' || ch == 'Q' || ch == 0x03) goto snake_done;
            if ((ch == 'w' || ch == 'k') && dy != 1)  last_dir = 0;
            else if ((ch == 's' || ch == 'j') && dy != -1) last_dir = 1;
            else if ((ch == 'a' || ch == 'h') && dx != 1)  last_dir = 2;
            else if ((ch == 'd' || ch == 'l') && dx != -1) last_dir = 3;
            /* Arrow keys */
            else if (ch == 0xB5 && dy != 1)  last_dir = 0;
            else if (ch == 0xB4 && dy != -1) last_dir = 1;
            else if (ch == 0xB6 && dx != 1)  last_dir = 2;
            else if (ch == 0xB7 && dx != -1) last_dir = 3;
            sleep_ms(10);
        }

        if (last_dir == 0) { dx = 0; dy = -1; }
        else if (last_dir == 1) { dx = 0; dy = 1; }
        else if (last_dir == 2) { dx = -1; dy = 0; }
        else if (last_dir == 3) { dx = 1; dy = 0; }

        int nx = sx[0] + dx;
        int ny = sy[0] + dy;
        if (nx < 0 || nx >= SNAKE_W || ny < 0 || ny >= SNAKE_H) {
            print_line("snake: wall hit; game over");
            goto snake_done;
        }
        for (int i = 0; i < len; i++) {
            if (sx[i] == nx && sy[i] == ny) {
                print_line("snake: self collision; game over");
                goto snake_done;
            }
        }

        bool grow = (nx == food_x && ny == food_y);
        int new_len = len + (grow && len < SNAKE_MAX_CELLS ? 1 : 0);
        for (int i = new_len - 1; i > 0; i--) {
            sx[i] = sx[i - 1];
            sy[i] = sy[i - 1];
        }
        sx[0] = nx;
        sy[0] = ny;
        len = new_len;

        if (grow) {
            score++;
            snake_spawn_food(&food_x, &food_y, sx, sy, len);
            /* Speed up every 5 points */
            if (speed_ms > 80 && score % 5 == 0) speed_ms -= 20;
        }
    }
snake_done:
    if (score > hi_score) {
        char sbuf[32];
        snprintf(sbuf, sizeof sbuf, "%d", score);
        sys_fwrite("/HISCORE.TXT", sbuf, (uint32_t)strlen(sbuf));
        char msg[48];
        snprintf(msg, sizeof msg, "New high score: %d!", score);
        print_line(msg);
    }
    print_line("Press any key...");
    (void)sys_getchar();
    sys_clear();
}

#define SPRITE_SCALE    11
#define SPRITE_ORIGIN_X 8
#define SPRITE_ORIGIN_Y 40
#define SPRITE_EXPORT_FILE "/SPRITE.H"
#define SPRITE_READ_MAX 1024

static sprite_t sprite_canvas;
static sprite_history_t sprite_history;

static void sprite_draw_pixels(const sprite_t *s, int px, int py, int scale) {
    for (int y = 0; y < SPRITE_SIDE; y++) {
        watchdog_update();
        for (int x = 0; x < SPRITE_SIDE; x++) {
            uint32_t colour = app_palette16[s->pixels[y * SPRITE_SIDE + x] & 0x0F];
            lcd_fill_rect((uint16_t)(px + x * scale), (uint16_t)(py + y * scale),
                          (uint16_t)scale, (uint16_t)scale, colour);
        }
    }
}

static void sprite_render(const sprite_t *s, int cx, int cy, int ink, const char *path,
                          const char *message) {
    char line[48];
    lcd_fill_rect(0, 0, LCD_WIDTH, LCD_HEIGHT, LCD_BLACK);
    lcd_draw_str(0, 0, "SPRITE STUDIO", LCD_WHITE, LCD_BLACK);
    snprintf(line, sizeof line, "16x16  COLOR %X  X:%d Y:%d", ink, cx, cy);
    lcd_draw_str(0, 16, line, LCD_GREY, LCD_BLACK);

    sprite_draw_pixels(s, SPRITE_ORIGIN_X, SPRITE_ORIGIN_Y, SPRITE_SCALE);
    for (int i = 0; i <= SPRITE_SIDE; i++) {
        int gx = SPRITE_ORIGIN_X + i * SPRITE_SCALE;
        int gy = SPRITE_ORIGIN_Y + i * SPRITE_SCALE;
        lcd_fill_rect((uint16_t)(gx - (i ? 1 : 0)), SPRITE_ORIGIN_Y, 1,
                      SPRITE_SIDE * SPRITE_SCALE + 1, LCD_DKGREY);
        lcd_fill_rect(SPRITE_ORIGIN_X, (uint16_t)(gy - (i ? 1 : 0)),
                      SPRITE_SIDE * SPRITE_SCALE + 1, 1, LCD_DKGREY);
    }
    lcd_draw_rect((uint16_t)(SPRITE_ORIGIN_X + cx * SPRITE_SCALE - 1),
                  (uint16_t)(SPRITE_ORIGIN_Y + cy * SPRITE_SCALE - 1),
                  SPRITE_SCALE + 2, SPRITE_SCALE + 2, LCD_WHITE);

    lcd_draw_str(228, 56, "PREVIEW 4x", LCD_GREY, LCD_BLACK);
    sprite_draw_pixels(s, 236, 72, 4);
    lcd_draw_rect(235, 71, 66, 66, LCD_DKGREY);
    lcd_draw_str(228, 148, "INK", LCD_GREY, LCD_BLACK);
    lcd_fill_rect(236, 164, 32, 24, app_palette16[ink & 15]);
    lcd_draw_rect(235, 163, 34, 26, LCD_WHITE);
    snprintf(line, sizeof line, "%.11s", path ? path : "");
    lcd_draw_str(228, 196, line, LCD_GREY, LCD_BLACK);

    for (int i = 0; i < SPRITE_COLOURS; i++) {
        int px = 16 + i * 18;
        lcd_fill_rect((uint16_t)(px + 1), 237, 16, 12, app_palette16[i]);
        lcd_draw_rect((uint16_t)px, 236, 18, 14, i == ink ? LCD_WHITE : LCD_DKGREY);
    }
    if (message && *message) lcd_draw_str(0, 216, message, LCD_YELLOW, LCD_BLACK);
    lcd_draw_str(0, 254, "ARROWS/WASD move   SPACE paint", LCD_WHITE, LCD_BLACK);
    lcd_draw_str(0, 270, "X erase  0-9 color  [ ] cycle", LCD_WHITE, LCD_BLACK);
    lcd_draw_str(0, 286, "U undo  Y redo  C clear", LCD_WHITE, LCD_BLACK);
    lcd_draw_str(0, 302, "P save  L load  E export  Q quit", LCD_WHITE, LCD_BLACK);
}

static int sprite_ask(const char *prompt, char *buf, size_t cap) {
    lcd_fill_rect(0, 0, LCD_WIDTH, 32, LCD_BLACK);
    lcd_set_cursor(0, 0);
    uint32_t old_fg = lcd_get_fg();
    lcd_set_fg(LCD_WHITE);
    int len = app_read_line(prompt, buf, cap);
    lcd_set_fg(old_fg);
    return len;
}

static bool sprite_save_file(const char *path, const sprite_t *s, char *message, size_t msg_sz) {
    char out[SPRITE_COLOUR_MAX + 1];
    char abs[APP_TOKEN_MAX];
    app_make_abs(path, abs, sizeof abs);
    int n = sprite_is_monochrome(s) ? sprite_export_legacy(s, out, sizeof out)
                                    : sprite_export_colour(s, out, sizeof out);
    if (n < 0) {
        snprintf(message, msg_sz, "sprite: encode failed");
        return false;
    }
    if (sys_fwrite(abs, out, (uint32_t)n) < 0) {
        snprintf(message, msg_sz, "sprite: save failed");
        return false;
    }
    snprintf(message, msg_sz, "sprite: saved %.24s", path);
    return true;
}

static bool sprite_load_file(const char *path, sprite_t *s, char *message, size_t msg_sz) {
    char abs[APP_TOKEN_MAX];
    char text[SPRITE_READ_MAX];
    app_make_abs(path, abs, sizeof abs);
    int n = legacy_text_read(abs, text, sizeof text);
    if (n < 0) {
        snprintf(message, msg_sz, "sprite: %s; canvas unchanged",
                 n == LEGACY_TEXT_TOO_LARGE ? "file exceeds capacity"
                                            : n == LEGACY_TEXT_BINARY ? "file is binary"
                                                                      : "read failed");
        return false;
    }
    if (n == 0) {
        snprintf(message, msg_sz, "sprite: missing or empty file");
        return false;
    }
    sprite_t loaded;
    if (sprite_import(text, (size_t)n, &loaded) != 0) {
        snprintf(message, msg_sz, "sprite: invalid file; canvas unchanged");
        return false;
    }
    sprite_history_push(&sprite_history, s);
    *s = loaded;
    snprintf(message, msg_sz, "sprite: loaded %.24s", path);
    return true;
}

static bool sprite_export_header(const char *sprite_path, const char *target, const sprite_t *s,
                                 char *message, size_t msg_sz) {
    char sprite_abs[APP_TOKEN_MAX];
    char target_abs[APP_TOKEN_MAX];
    app_make_abs(sprite_path, sprite_abs, sizeof sprite_abs);
    app_make_abs(target, target_abs, sizeof target_abs);
    if (strcmp(sprite_abs, target_abs) == 0) {
        snprintf(message, msg_sz, "sprite: refusing to overwrite the sprite");
        return false;
    }
    int n = sprite_export_asset(s, target_abs, app_palette16, (char *)g_app_io_buf,
                                APP_READ_MAX + 1);
    if (n < 0) {
        snprintf(message, msg_sz, "sprite: asset is too large");
        return false;
    }
    if (sys_fwrite(target_abs, g_app_io_buf, (uint32_t)n) < 0) {
        snprintf(message, msg_sz, "sprite: export failed");
        return false;
    }
    snprintf(message, msg_sz, "sprite: exported %.20s", target);
    return true;
}

void app_sprite(const char *arg) {
    char path[APP_TOKEN_MAX];
    next_token(arg, path, sizeof path);
    if (!*path) copy_cstr(path, sizeof path, SPRITE_FILE);

    sprite_clear(&sprite_canvas);
    sprite_history_reset(&sprite_history);
    int cur_x = 0;
    int cur_y = 0;
    int ink = 1;
    char message[64] = "";

    bool cursor_was_enabled = lcd_cursor_enabled();
    bool cursor_block = lcd_cursor_is_block();
    lcd_cursor_enable(false, false);

    while (1) {
        sprite_render(&sprite_canvas, cur_x, cur_y, ink, path, message);
        int ch = sys_getchar();
        if (ch == 'q' || ch == 'Q' || ch == 0x03) break;
        if (ch == 27) {
            int seq = sys_getchar();
            if (seq == '[') {
                int dir = sys_getchar();
                ch = dir == 'A' ? 0xB5 : dir == 'B' ? 0xB4 : dir == 'D' ? 0xB6
                     : dir == 'C' ? 0xB7 : 0;
            } else {
                ch = 0;
            }
        }

        if ((ch == 'w' || ch == 'W' || ch == 0xB5) && cur_y > 0) cur_y--;
        else if ((ch == 's' || ch == 'S' || ch == 0xB4) && cur_y < SPRITE_SIDE - 1) cur_y++;
        else if ((ch == 'a' || ch == 'A' || ch == 0xB6) && cur_x > 0) cur_x--;
        else if ((ch == 'd' || ch == 'D' || ch == 0xB7) && cur_x < SPRITE_SIDE - 1) cur_x++;
        else if (ch == ' ' || ch == 'x' || ch == 'X') {
            uint8_t value = ch == ' ' ? (uint8_t)ink : 0;
            if (sprite_get(&sprite_canvas, cur_x, cur_y) != value) {
                sprite_history_push(&sprite_history, &sprite_canvas);
                sprite_set(&sprite_canvas, cur_x, cur_y, value);
            }
        } else if (ch >= '0' && ch <= '9') {
            ink = ch - '0';
            snprintf(message, sizeof message, "sprite: colour %X", ink);
        } else if (ch == '[') {
            ink = (ink + SPRITE_COLOURS - 1) % SPRITE_COLOURS;
            snprintf(message, sizeof message, "sprite: colour %X", ink);
        } else if (ch == ']') {
            ink = (ink + 1) % SPRITE_COLOURS;
            snprintf(message, sizeof message, "sprite: colour %X", ink);
        } else if (ch == 'u' || ch == 'U') {
            if (sprite_history_undo(&sprite_history, &sprite_canvas))
                snprintf(message, sizeof message, "sprite: undo");
            else
                snprintf(message, sizeof message, "sprite: nothing to undo");
        } else if (ch == 'y' || ch == 'Y') {
            if (sprite_history_redo(&sprite_history, &sprite_canvas))
                snprintf(message, sizeof message, "sprite: redo");
            else
                snprintf(message, sizeof message, "sprite: nothing to redo");
        } else if (ch == 'c' || ch == 'C') {
            sprite_history_push(&sprite_history, &sprite_canvas);
            sprite_clear(&sprite_canvas);
            snprintf(message, sizeof message, "sprite: cleared");
        } else if (ch == 'p' || ch == 'P') {
            char filename[64];
            kbd_clear_repeat();
            int len = sprite_ask("Save to (blank keeps current): ", filename, sizeof filename);
            if (len < 0) {
                snprintf(message, sizeof message, "sprite: save cancelled");
            } else {
                if (len > 0) copy_cstr(path, sizeof path, filename);
                sprite_save_file(path, &sprite_canvas, message, sizeof message);
            }
        } else if (ch == 'l' || ch == 'L') {
            char filename[64];
            kbd_clear_repeat();
            int len = sprite_ask("Load from (blank keeps current): ", filename, sizeof filename);
            if (len < 0) {
                snprintf(message, sizeof message, "sprite: load cancelled");
            } else {
                if (len > 0) copy_cstr(path, sizeof path, filename);
                sprite_load_file(path, &sprite_canvas, message, sizeof message);
            }
        } else if (ch == 'e' || ch == 'E') {
            char filename[64];
            kbd_clear_repeat();
            int len = sprite_ask("Export header to: ", filename, sizeof filename);
            if (len < 0) {
                snprintf(message, sizeof message, "sprite: export cancelled");
            } else {
                const char *target = len > 0 ? filename : SPRITE_EXPORT_FILE;
                sprite_export_header(path, target, &sprite_canvas, message, sizeof message);
            }
        }
    }
    sys_clear();
    lcd_cursor_enable(cursor_was_enabled, cursor_block);
}

void app_games(const char *arg) {
    char cmd[APP_TOKEN_MAX];
    const char *s = next_token(arg, cmd, sizeof cmd);

    if (!*cmd) {
        print_line("Games pack");
        print_line("  1 dice rolls");
        print_line("  2 coin flips");
        print_line("  3 guess-the-number");
        print_line("  4 snake");
        print_line("  5 HB Tetris");
        print_line("  6 HB Galaga");
        print_line("  q return");
        int ch = sys_getchar();
        sys_putchar('\n');
        if (ch == '1') app_dice("");
        else if (ch == '2') app_coin("");
        else if (ch == '3') app_guess("");
        else if (ch == '4') app_snake("");
        else if (ch == '5') app_tetris("");
        else if (ch == '6') app_galaga("");
        return;
    }

    if (ci_eq(cmd, "dice")) app_dice(s);
    else if (ci_eq(cmd, "coin")) app_coin(s);
    else if (ci_eq(cmd, "guess")) app_guess(s);
    else if (ci_eq(cmd, "snake")) app_snake(s);
    else if (ci_eq(cmd, "tetris")) app_tetris(s);
    else if (ci_eq(cmd, "galaga")) app_galaga(s);
    else print_line("usage: games [dice|coin|guess|snake|tetris|galaga]");
}

/* ============================================================
 * Minesweeper
 * ============================================================ */
#define MS_W    9
#define MS_H    9
#define MS_MINES 10

static void ms_reveal_flood(uint8_t state[MS_H][MS_W],
                             const uint8_t board[MS_H][MS_W],
                             int rx, int ry) {
    int stk[MS_W * MS_H][2];
    int top = 0;
    stk[top][0] = rx; stk[top][1] = ry; top++;
    while (top > 0) {
        top--;
        int x = stk[top][0], y = stk[top][1];
        if (x < 0 || x >= MS_W || y < 0 || y >= MS_H) continue;
        if (state[y][x] != 0) continue;
        state[y][x] = 1;
        if (board[y][x] == 0) {
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    if (dy == 0 && dx == 0) continue;
                    int nx = x + dx, ny = y + dy;
                    if (nx >= 0 && nx < MS_W && ny >= 0 && ny < MS_H
                            && state[ny][nx] == 0 && top < MS_W * MS_H - 1) {
                        stk[top][0] = nx; stk[top][1] = ny; top++;
                    }
                }
        }
    }
}

void app_minesweeper(const char *arg) {
    (void)arg;
    static uint8_t state[MS_H][MS_W];  /* 0=hidden, 1=revealed, 2=flagged */
    static uint8_t board[MS_H][MS_W];  /* 9=mine, 0-8=adjacent count */
    bool game_over, won;

restart:
    memset(state, 0, sizeof state);
    memset(board, 0, sizeof board);

    /* Place mines */
    int placed = 0;
    while (placed < MS_MINES) {
        int x = (int)(games_rand_u32() % MS_W);
        int y = (int)(games_rand_u32() % MS_H);
        if (board[y][x] != 9) { board[y][x] = 9; placed++; }
    }
    /* Compute adjacency counts */
    for (int y = 0; y < MS_H; y++) {
        for (int x = 0; x < MS_W; x++) {
            if (board[y][x] == 9) continue;
            int cnt = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx, ny = y + dy;
                    if (nx >= 0 && nx < MS_W && ny >= 0 && ny < MS_H
                            && board[ny][nx] == 9) cnt++;
                }
            board[y][x] = (uint8_t)cnt;
        }
    }

    int cx = 0, cy = 0;
    game_over = false; won = false;

    while (1) {
        watchdog_update();
        sys_clear();
        int flags = 0;
        for (int y = 0; y < MS_H; y++)
            for (int x = 0; x < MS_W; x++)
                if (state[y][x] == 2) flags++;

        char hdr[64];
        snprintf(hdr, sizeof hdr, "Minesweeper  mines:%d  flags:%d", MS_MINES, flags);
        print_line(hdr);
        print_line("Arrows=move  Enter=reveal  f=flag  r=new  q=quit");

        for (int y = 0; y < MS_H; y++) {
            char row[MS_W * 2 + 4];
            int ri = 0;
            for (int x = 0; x < MS_W; x++) {
                row[ri++] = (x == cx && y == cy) ? '[' : ' ';
                if (game_over && board[y][x] == 9)
                    row[ri++] = '*';
                else if (state[y][x] == 0)
                    row[ri++] = '.';
                else if (state[y][x] == 2)
                    row[ri++] = 'F';
                else if (board[y][x] == 0)
                    row[ri++] = ' ';
                else
                    row[ri++] = (char)('0' + board[y][x]);
                if (x == cx && y == cy) row[ri++] = ']';
            }
            row[ri] = '\0';
            print_line(row);
        }

        if (won)       { print_line("*** YOU WIN! ***  r=new  q=quit"); }
        if (game_over && !won) { print_line("*** BOOM! ***  r=new  q=quit"); }

        int ch = sys_getchar();
        if (ch == 'q' || ch == 0x03) return;
        if (ch == 'r') goto restart;

        if (!game_over) {
            if      (ch == 0xB5 && cy > 0)        cy--;
            else if (ch == 0xB4 && cy < MS_H - 1) cy++;
            else if (ch == 0xB6 && cx > 0)        cx--;
            else if (ch == 0xB7 && cx < MS_W - 1) cx++;
            else if (ch == 'f') {
                if      (state[cy][cx] == 0) state[cy][cx] = 2;
                else if (state[cy][cx] == 2) state[cy][cx] = 0;
            } else if (ch == '\r' || ch == '\n') {
                if (state[cy][cx] == 2) continue;
                if (board[cy][cx] == 9) {
                    state[cy][cx] = 1;
                    game_over = true;
                } else {
                    ms_reveal_flood(state, board, cx, cy);
                    int still_hidden = 0;
                    for (int y = 0; y < MS_H; y++)
                        for (int x = 0; x < MS_W; x++)
                            if (state[y][x] == 0 && board[y][x] != 9) still_hidden++;
                    if (still_hidden == 0) { won = true; game_over = true; }
                }
            }
        }
    }
}

/* ============================================================
 * New programs: life, tetris, mandelbrot, piano, forth
 * ============================================================ */

/* ============================================================
 * New programs: life, tetris, mandelbrot, piano, forth
 * ============================================================ */

/* 2048 */
#define G2048_SZ 4

static void g2048_add_tile(uint16_t board[G2048_SZ][G2048_SZ]) {
    int ex[G2048_SZ * G2048_SZ], ey[G2048_SZ * G2048_SZ];
    int ne = 0;
    for (int y = 0; y < G2048_SZ; y++)
        for (int x = 0; x < G2048_SZ; x++)
            if (board[y][x] == 0) { ex[ne] = x; ey[ne] = y; ne++; }
    if (ne == 0) return;
    int i = (int)(games_rand_u32() % (uint32_t)ne);
    board[ey[i]][ex[i]] = (games_rand_u32() % 10 < 9) ? 2 : 4;
}

void app_2048(const char *arg) {
    (void)arg;
    static uint16_t board[G2048_SZ][G2048_SZ];
    int score = 0;

restart:
    memset(board, 0, sizeof board);
    score = 0;
    g2048_add_tile(board); g2048_add_tile(board);

    while (1) {
        watchdog_update();
        sys_clear();
        char hdr2048[32];
        snprintf(hdr2048, sizeof hdr2048, "2048  score:%d", score);
        print_line(hdr2048);
        print_line("Arrows=move  r=new  q=quit");
        for (int y = 0; y < G2048_SZ; y++) {
            char row[G2048_SZ * 7 + 2];
            int ri = 0;
            row[ri++] = '|';
            for (int x = 0; x < G2048_SZ; x++) {
                if (board[y][x])
                    ri += snprintf(row + ri, (size_t)(sizeof row - ri - 1),
                                   "%5u|", (unsigned)board[y][x]);
                else {
                    memcpy(row + ri, "     |", 6); ri += 6;
                }
            }
            row[ri] = '\0';
            print_line(row);
        }

        bool has_2048 = false, has_empty = false, has_merge = false;
        for (int y = 0; y < G2048_SZ; y++)
            for (int x = 0; x < G2048_SZ; x++) {
                if (board[y][x] == 2048) has_2048 = true;
                if (board[y][x] == 0)    has_empty = true;
                if (x + 1 < G2048_SZ && board[y][x] == board[y][x+1] && board[y][x]) has_merge = true;
                if (y + 1 < G2048_SZ && board[y][x] == board[y+1][x] && board[y][x]) has_merge = true;
            }
        if (has_2048) { print_line("*** 2048! ***  r=new  q=quit"); }
        if (!has_empty && !has_merge) { print_line("Game over!  r=new  q=quit"); }

        int ch = sys_getchar();
        if (ch == 'q' || ch == 0x03) return;
        if (ch == 'r') goto restart;
        if (ch != 0xB5 && ch != 0xB4 && ch != 0xB6 && ch != 0xB7) continue;

        bool moved = false;

        if (ch == 0xB6 || ch == 0xB7) { /* left / right */
            int forward = (ch == 0xB6);  /* 0xB6=left, slide toward x=0 */
            for (int y = 0; y < G2048_SZ; y++) {
                uint16_t v[G2048_SZ];
                int vi = 0;
                if (forward) {
                    for (int x = 0; x < G2048_SZ; x++) if (board[y][x]) v[vi++] = board[y][x];
                } else {
                    for (int x = G2048_SZ - 1; x >= 0; x--) if (board[y][x]) v[vi++] = board[y][x];
                }
                for (int i = 0; i + 1 < vi; i++) {
                    if (v[i] == v[i+1]) {
                        v[i] = (uint16_t)(v[i] * 2); score += v[i];
                        for (int j = i+1; j+1 < vi; j++) v[j] = v[j+1];
                        vi--;
                    }
                }
                while (vi < G2048_SZ) v[vi++] = 0;
                if (forward) {
                    for (int x = 0; x < G2048_SZ; x++) { if (board[y][x] != v[x]) moved = true; board[y][x] = v[x]; }
                } else {
                    for (int x = G2048_SZ - 1; x >= 0; x--) {
                        int i = G2048_SZ - 1 - x;
                        if (board[y][x] != v[i]) moved = true;
                        board[y][x] = v[i];
                    }
                }
            }
        } else { /* up / down */
            int upward = (ch == 0xB5);
            for (int x = 0; x < G2048_SZ; x++) {
                uint16_t v[G2048_SZ];
                int vi = 0;
                if (upward) {
                    for (int y = 0; y < G2048_SZ; y++) if (board[y][x]) v[vi++] = board[y][x];
                } else {
                    for (int y = G2048_SZ - 1; y >= 0; y--) if (board[y][x]) v[vi++] = board[y][x];
                }
                for (int i = 0; i + 1 < vi; i++) {
                    if (v[i] == v[i+1]) {
                        v[i] = (uint16_t)(v[i] * 2); score += v[i];
                        for (int j = i+1; j+1 < vi; j++) v[j] = v[j+1];
                        vi--;
                    }
                }
                while (vi < G2048_SZ) v[vi++] = 0;
                if (upward) {
                    for (int y = 0; y < G2048_SZ; y++) { if (board[y][x] != v[y]) moved = true; board[y][x] = v[y]; }
                } else {
                    for (int y = G2048_SZ - 1; y >= 0; y--) {
                        int i = G2048_SZ - 1 - y;
                        if (board[y][x] != v[i]) moved = true;
                        board[y][x] = v[i];
                    }
                }
            }
        }
        if (moved) g2048_add_tile(board);
    }
}

/* Conway's Game of Life */
#define LIFE_W 38
#define LIFE_H 16
void app_life(const char *arg) {
    (void)arg;
    static uint8_t grid[LIFE_H][LIFE_W];
    static uint8_t next[LIFE_H][LIFE_W];

    /* Random seed */
    for (int y = 0; y < LIFE_H; y++)
        for (int x = 0; x < LIFE_W; x++)
            grid[y][x] = (games_rand_u32() % 3 == 0) ? 1 : 0;

    int gen = 0;
    while (1) {
        sys_clear();
        char hdr[48];
        snprintf(hdr, sizeof hdr, "Game of Life  gen:%d  q=quit r=reset", gen);
        print_line(hdr);

        for (int y = 0; y < LIFE_H; y++) {
            char row[LIFE_W + 1];
            for (int x = 0; x < LIFE_W; x++)
                row[x] = grid[y][x] ? '#' : '.';
            row[LIFE_W] = '\0';
            print_line(row);
        }

        /* Check for quit or let the gen advance */
        for (int w = 0; w < 3; w++) {
            watchdog_update();
            int ch = getchar_timeout_us(0);
            if (ch == PICO_ERROR_TIMEOUT) ch = kbd_getc();
            if (ch == 'q' || ch == 0x03) { sys_clear(); return; }
            if (ch == 'r') {
                for (int y2 = 0; y2 < LIFE_H; y2++)
                    for (int x2 = 0; x2 < LIFE_W; x2++)
                        grid[y2][x2] = (games_rand_u32() % 3 == 0) ? 1 : 0;
                gen = 0;
                goto life_next;
            }
            sleep_ms(100);
        }

        /* Next generation */
        for (int y = 0; y < LIFE_H; y++) {
            for (int x = 0; x < LIFE_W; x++) {
                int neighbors = 0;
                for (int dy = -1; dy <= 1; dy++) {
                    for (int dx = -1; dx <= 1; dx++) {
                        if (dx == 0 && dy == 0) continue;
                        int ny = (y + dy + LIFE_H) % LIFE_H;
                        int nx = (x + dx + LIFE_W) % LIFE_W;
                        neighbors += grid[ny][nx];
                    }
                }
                if (grid[y][x])
                    next[y][x] = (neighbors == 2 || neighbors == 3) ? 1 : 0;
                else
                    next[y][x] = (neighbors == 3) ? 1 : 0;
            }
        }
        memcpy(grid, next, sizeof grid);
        gen++;
        life_next:;
    }
}

/* Graphical falling blocks. Render only changed cells; no framebuffer. */
#define BW 10
#define BH 20
#define BC 13
static const uint16_t shapes[7][4] = {
    {0x0F00,0x2222,0x00F0,0x4444}, {0x6600,0x6600,0x6600,0x6600},
    {0x0E40,0x4C40,0x4E00,0x4640}, {0x06C0,0x8C40,0x6C00,0x4620},
    {0x0C60,0x4C80,0xC600,0x2640}, {0x0E80,0xC440,0x2E00,0x44C0},
    {0x0E20,0x44C0,0x8E00,0xC440}
};
static const uint32_t block_colors[] = {
    0x18232E,0x48C9DD,0xE9C65A,0xB98BE7,0x62C58B,0xE66F78,0x6C91EA,0xE9A05B
};
static bool block_bit(int t,int r,int y,int x) {
    return (shapes[t][r] & (0x8000u >> (y*4+x))) != 0;
}
static bool block_fits(uint8_t b[BH][BW],int t,int r,int px,int py) {
    for(int y=0;y<4;y++) for(int x=0;x<4;x++) if(block_bit(t,r,y,x)) {
        int xx=px+x, yy=py+y;
        if(xx<0 || xx>=BW || yy<0 || yy>=BH || b[yy][xx]) return false;
    }
    return true;
}
static int block_next(uint8_t bag[7],int *at) {
    if(*at>=7) {
        for(int i=0;i<7;i++) bag[i]=(uint8_t)i;
        for(int i=6;i>0;i--) {
            int j=(int)(games_rand_u32()%(uint32_t)(i+1));
            uint8_t tmp=bag[i]; bag[i]=bag[j]; bag[j]=tmp;
        }
        *at=0;
    }
    return bag[(*at)++];
}
static void block_cell(int x,int y,int size,uint8_t v) {
    lcd_fill_rect((uint16_t)x,(uint16_t)y,(uint16_t)(size-1),(uint16_t)(size-1),block_colors[v]);
    if(v) {
        lcd_draw_hline((uint16_t)(x+1),(uint16_t)(y+1),(uint16_t)(size-3),0xF0E9DB);
        lcd_draw_vline((uint16_t)(x+1),(uint16_t)(y+2),(uint16_t)(size-4),0xF0E9DB);
    }
}
static void block_label(int x,int y,const char *s) {
    lcd_draw_str((uint16_t)x,(uint16_t)y,s,0xE9DFCA,0x101820);
}
static void block_hud(unsigned score,unsigned lines,int next) {
    char s[20];
    lcd_fill_rect(159,46,151,138,0x101820);
    block_label(166,48,"SCORE");
    snprintf(s,sizeof s,"%lu",(unsigned long)score); block_label(166,66,s);
    snprintf(s,sizeof s,"LINES %u",lines); block_label(166,88,s);
    snprintf(s,sizeof s,"LEVEL %u",1+lines/10); block_label(166,106,s);
    block_label(166,130,"NEXT");
    for(int y=0;y<4;y++) for(int x=0;x<4;x++)
        block_cell(242+x*12,130+y*12,12,block_bit(next,0,y,x)?(uint8_t)(next+1):0);
}
void app_tetris(const char *arg) {
    (void)arg;
    uint8_t board[BH][BW]={0}, shown[BH][BW], display[BH][BW], bag[7];
    memset(shown,255,sizeof shown);
    int at=7, t=block_next(bag,&at), next=block_next(bag,&at);
    int r=0, px=3, py=0;
    unsigned score=0,lines=0;
    bool paused=false, over=false, quit=false, dirty=true,hud=true;
    uint32_t oldfg=lcd_get_fg(),oldbg=lcd_get_bg();
    bool cursor=lcd_cursor_enabled(), cursor_block=lcd_cursor_is_block();
    lcd_cursor_enable(false,false);
    lcd_cls(0x101820);
    lcd_draw_str(12,6,"HB TETRIS",0xE9C65A,0x101820);
    lcd_draw_rect(11,29,132,262,0x607382);
    block_label(166,192,"A D  move");
    block_label(166,210,"W    rotate");
    block_label(166,228,"S    down");
    block_label(166,246,"SPACE drop");
    block_label(166,264,"P pause Q quit");
    uint32_t last=sys_time_ms();
    while(!over && !quit) {
        watchdog_update();
        if(hud) { block_hud(score,lines,next); hud=false; }
        if(dirty) {
            memcpy(display,board,sizeof board);
            for(int y=0;y<4;y++) for(int x=0;x<4;x++)
                if(block_bit(t,r,y,x)) display[py+y][px+x]=(uint8_t)(t+1);
            for(int y=0;y<BH;y++) for(int x=0;x<BW;x++)
                if(display[y][x]!=shown[y][x]) {
                    block_cell(12+x*BC,30+y*BC,BC,display[y][x]);
                    shown[y][x]=display[y][x];
                }
            dirty=false;
        }
        int ch=getchar_timeout_us(0);
        if(ch==PICO_ERROR_TIMEOUT) ch=kbd_getc();
        if(ch=='q'||ch=='Q'||ch==27||ch==3) break;
        if(ch=='p'||ch=='P') {
            paused=!paused; last=sys_time_ms();
            block_label(166,284,paused?"PAUSED ":"       ");
        }
        if(paused) { sleep_ms(15); continue; }
        int dx=(ch=='a'||ch=='A'||ch==0xB6)?-1:(ch=='d'||ch=='D'||ch==0xB7)?1:0;
        if(dx && block_fits(board,t,r,px+dx,py)) { px+=dx;dirty=true; }
        if(ch=='w'||ch=='W'||ch==0xB5) {
            int nr=(r+1)%4;
            const int kicks[]={0,-1,1,-2,2};
            for(unsigned i=0;i<sizeof kicks/sizeof kicks[0];i++)
                if(block_fits(board,t,nr,px+kicks[i],py)) { px+=kicks[i];r=nr;dirty=true;break; }
        }
        uint32_t interval=lines/10>=14?100:800-50*(lines/10);
        bool hard=ch==' ', soft=ch=='s'||ch=='S'||ch==0xB4;
        if(hard||soft||sys_time_ms()-last>=interval) {
            last=sys_time_ms();
            if(hard) {
                while(block_fits(board,t,r,px,py+1)) {py++;score+=2;}
                hud=true;
            }
            if(!hard && block_fits(board,t,r,px,py+1)) {
                py++;dirty=true;
                if(soft) {score++;hud=true;}
            } else {
                for(int y=0;y<4;y++) for(int x=0;x<4;x++)
                    if(block_bit(t,r,y,x)) board[py+y][px+x]=(uint8_t)(t+1);
                unsigned cleared=0;
                for(int y=BH-1;y>=0;y--) {
                    bool full=true;
                    for(int x=0;x<BW;x++) if(!board[y][x]) full=false;
                    if(full) {memmove(board[1],board[0],(size_t)y*BW);memset(board[0],0,BW);cleared++;y++;}
                }
                const unsigned points[]={0,100,300,500,800};
                score+=points[cleared]*(1+lines/10); lines+=cleared;
                t=next;next=block_next(bag,&at);r=0;px=3;py=0;
                over=!block_fits(board,t,r,px,py);
                dirty=true;hud=true;
            }
        }
        sleep_ms(10);
    }
    if(over) {
        block_label(166,284,"GAME OVER");
        block_label(166,300,"Press any key");
        (void)sys_getchar();
    }
    lcd_set_fg(oldfg);lcd_set_bg(oldbg);sys_clear();
    lcd_cursor_enable(cursor,cursor_block);
    char msg[64]; snprintf(msg,sizeof msg,"HB Tetris: score %u, lines %u",score,lines);
    print_line(msg);
}

/* HB Galaga: original fixed-screen arcade shooter, no external assets. */
#define GX 8
#define GY 34
#define GW 304
#define GH 268
#define GN 24
typedef struct { int x,y; bool live; } hb_shot_t;
static const uint8_t alien_art[3][8]={
    {0x24,0x18,0x7E,0xDB,0xFF,0xBD,0x24,0x42},
    {0x18,0x3C,0x7E,0xDB,0xFF,0x66,0xA5,0x42},
    {0x3C,0x7E,0xDB,0xFF,0x7E,0x24,0x66,0x81}
};
static const uint8_t ship_art[8]={0x18,0x18,0x3C,0x3C,0x7E,0xFF,0xDB,0x99};
static void gal_sprite(int x,int y,const uint8_t art[8],uint32_t color) {
    for(int r=0;r<8;r++) for(int c=0;c<8;c++)
        if(art[r]&(0x80u>>c)) lcd_fill_rect((uint16_t)(x+c*2),(uint16_t)(y+r*2),2,2,color);
}
static void gal_clear(int x,int y,int w,int h) {
    lcd_fill_rect((uint16_t)x,(uint16_t)y,(uint16_t)w,(uint16_t)h,0x08111F);
}
static void gal_hud(unsigned score,unsigned wave,unsigned lives) {
    char s[40]; snprintf(s,sizeof s,"SCORE %06u  W%02u  SHIPS %u",score,wave,lives);
    lcd_fill_rect(8,18,304,16,0x08111F);
    lcd_draw_str(8,18,s,0xD9E9F5,0x08111F);
}
void app_galaga(const char *arg) {
    (void)arg;
    bool alive[GN]; hb_shot_t shots[4]={{0}}, enemy={0};
    int ship=152, oldship=-1, fx=32,fy=48,oldfx=-1,oldfy=-1,dir=1;
    int dive=-1, dx=0,dy=0,old_dx=-1,old_dy=-1;
    unsigned score=0,wave=1,lives=3,remaining=GN;
    bool quit=false,paused=false;
    uint32_t fg=lcd_get_fg(),bg=lcd_get_bg();
    bool cursor=lcd_cursor_enabled(),cb=lcd_cursor_is_block();
    lcd_cursor_enable(false,false);lcd_cls(0x08111F);
    lcd_draw_str(8,0,"HB GALAGA",0xF6CA63,0x08111F);
    lcd_draw_str(136,0,"HONEY BADGER",0x7BCFE9,0x08111F);
    lcd_draw_rect(7,33,306,270,0x344E69);
    lcd_draw_str(8,304,"A/D MOVE  SPACE FIRE  P PAUSE  Q QUIT",0xB1C4D9,0x08111F);
    memset(alive,1,sizeof alive);
    gal_hud(score,wave,lives);
    uint32_t last=sys_time_ms(), formation=last, attack=last, fire=last;
    while(!quit && lives) {
        watchdog_update();
        int ch=getchar_timeout_us(0); if(ch==PICO_ERROR_TIMEOUT) ch=kbd_getc();
        if(ch=='q'||ch=='Q'||ch==27||ch==3) break;
        if(ch=='p'||ch=='P') {
            paused=!paused;
            lcd_draw_str(128,174,paused?"PAUSED":"      ",0xF6CA63,0x08111F);
            if(!paused) { oldfx=-1;oldship=-1; formation=attack=last=sys_time_ms(); }
        }
        if(paused) {sleep_ms(15);continue;}
        if(ch=='a'||ch=='A'||ch==0xB6) ship-=8;
        if(ch=='d'||ch=='D'||ch==0xB7) ship+=8;
        if(ship<GX) ship=GX;
        if(ship>GX+GW-16) ship=GX+GW-16;
        uint32_t now=sys_time_ms();
        if(ch==' ' && now-fire>=100) {
            for(int i=0;i<4;i++) if(!shots[i].live) {
                shots[i]=(hb_shot_t){ship+7,278,true};fire=now;break;
            }
        }
        if(now-last<45) {sleep_ms(5);continue;}
        last=now;
        /* Erase previous dynamic objects first, then redraw current objects. */
        if(oldship>=0) gal_clear(oldship,280,16,16);
        if(oldfx>=0) for(int i=0;i<GN;i++)
            gal_clear(oldfx+(i%8)*30,oldfy+(i/8)*25,16,16);
        if(old_dx>=0) gal_clear(old_dx,old_dy,16,16);
        for(int i=0;i<4;i++) if(shots[i].live) gal_clear(shots[i].x,shots[i].y,2,7);
        if(enemy.live) gal_clear(enemy.x,enemy.y,3,7);
        uint32_t speed=wave>=8?90:250-20*wave;
        if(now-formation>=speed) {
            formation=now;fx+=dir*5;
            if(fx<16||fx>76) {fx-=dir*5;dir=-dir;}
        }
        if(dive<0 && now-attack>=1600) {
            attack=now;
            for(int n=0;n<GN;n++) {
                int i=(int)(games_rand_u32()%GN);
                if(alive[i]) {dive=i;dx=fx+(i%8)*30;dy=fy+(i/8)*25;break;}
            }
        }
        if(dive>=0) {
            dy+=3; dx+=(ship>dx?1:ship<dx?-1:0);
            if(dy>=280) {
                if(dx<ship+16&&dx+16>ship) {lives--;gal_hud(score,wave,lives);}
                dive=-1;
            }
        }
        if(!enemy.live && now-attack>350 && now%11<3) {
            for(int i=GN-1;i>=0;i--) if(alive[i]&&i!=dive) {
                enemy=(hb_shot_t){fx+(i%8)*30+7,fy+(i/8)*25+16,true};break;
            }
        }
        if(enemy.live) {
            enemy.y+=4;
            if(enemy.y>=280&&enemy.y<296&&enemy.x>=ship&&enemy.x<ship+16) {
                enemy.live=false;if(lives) lives--;gal_hud(score,wave,lives);
            } else if(enemy.y>294) enemy.live=false;
        }
        for(int j=0;j<4;j++) if(shots[j].live) {
            shots[j].y-=7;
            if(shots[j].y<GY) {shots[j].live=false;continue;}
            for(int i=0;i<GN;i++) if(alive[i]) {
                int ax=i==dive?dx:fx+(i%8)*30, ay=i==dive?dy:fy+(i/8)*25;
                if(shots[j].x>=ax&&shots[j].x<ax+16&&shots[j].y<ay+16&&shots[j].y+7>=ay) {
                    alive[i]=false;shots[j].live=false;remaining--;
                    score+=(i==dive?150:50+(2-i/8)*25);
                    if(i==dive) dive=-1;
                    gal_hud(score,wave,lives);break;
                }
            }
        }
        if(!remaining) {
            wave++;remaining=GN;memset(alive,1,sizeof alive);dive=-1;
            fx=32;dir=1;gal_hud(score,wave,lives);
        }
        for(int i=0;i<GN;i++) if(alive[i]&&i!=dive)
            gal_sprite(fx+(i%8)*30,fy+(i/8)*25,alien_art[i/8],
                       i/8==0?0xF4C35B:i/8==1?0xE97597:0x62CDE5);
        if(dive>=0) gal_sprite(dx,dy,alien_art[dive/8],0xF18D54);
        for(int i=0;i<4;i++) if(shots[i].live)
            lcd_fill_rect((uint16_t)shots[i].x,(uint16_t)shots[i].y,2,7,0xF7F2AD);
        if(enemy.live) lcd_fill_rect((uint16_t)enemy.x,(uint16_t)enemy.y,3,7,0xFF785B);
        gal_sprite(ship,280,ship_art,0xA8E5EF);
        oldship=ship;oldfx=fx;oldfy=fy;old_dx=dive>=0?dx:-1;old_dy=dy;
    }
    if(!lives) {
        lcd_draw_str(104,160,"GAME OVER",0xF6CA63,0x08111F);
        lcd_draw_str(104,180,"Press any key",0xD9E9F5,0x08111F);
        (void)sys_getchar();
    }
    lcd_set_fg(fg);lcd_set_bg(bg);sys_clear();lcd_cursor_enable(cursor,cb);
    char msg[64];snprintf(msg,sizeof msg,"HB Galaga: score %u, wave %u",score,wave);print_line(msg);
}
