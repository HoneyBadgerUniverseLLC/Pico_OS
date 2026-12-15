#include "apps/app_internal.h"
#include "core/documents.h"
#include "syscall.h"
#include "ui/ui.h"
#include <stdlib.h>
#include <stdio.h>

static recent_list_t *history;

void documents_clear(void) {
    free(history);
    history = NULL;
}

void documents_note(const char *path) {
    if (!app_settings_get()->track_recent) return;
    if (!history) history = calloc(1, sizeof *history);
    if (history) recent_touch(history, path);
}

/* Render bounded chunks directly to LCD. File bytes never enter the shell
   or terminal escape parser. Hold the current page's start for redraw. */
static void view_file(const char *path, fat_file_t file, bool hex) {
    bool previous = ui_fullscreen();
    ui_set_fullscreen(true);
    fat_file_t start = file;
    for (;;) {
        ui_clear();
        ui_header(hex ? "Hex" : "Read", path);
        fat_file_t next = start;
        unsigned rows = LCD_ROWS-2;
        unsigned wanted = hex ? rows*8 : rows*LCD_COLS;
        if (wanted > next.size-next.cur_offset) wanted = next.size-next.cur_offset;
        if (wanted && fat_read(&next, g_app_io_buf, wanted) != (int32_t)wanted) {
            ui_footer("Read failed. Press any key");
            (void)sys_getchar();
            break;
        }
        if (start.cur_offset == 0) documents_note(path);
        unsigned used = 0;
        for (unsigned y=1; y<=rows && used<wanted; ++y) {
            char line[LCD_COLS+1];
            int col = 0;
            if (hex) {
                col = snprintf(line, sizeof line, "%08lX ", (unsigned long)start.cur_offset+used);
                for (int j=0; j<8 && used<wanted; ++j)
                    col += snprintf(line+col, sizeof line-(size_t)col, " %02X", (unsigned)g_app_io_buf[used++]);
            } else {
                while (used<wanted && col<LCD_COLS) {
                    unsigned char c = g_app_io_buf[used++];
                    if (c == '\n') break;
                    if (c == '\r') continue;
                    line[col++] = c == '\t' ? ' ' : c >= 32 && c <= 126 ? (char)c : '.';
                }
                line[col] = 0;
            }
            for (int x=0; x<col; ++x) lcd_draw_cell(x, (int)y, line[x], ui_color(UI_TEXT), ui_bg());
        }
        bool more = used < file.size-start.cur_offset;
        ui_footer(more ? "Space Next  H Hex/Text  A Top  Q Exit" : "End  H Hex/Text  A Top  Q Exit");
        int k = sys_getchar();
        if (k == 'q' || k == 'Q' || k == 27 || k == 3) break;
        if (k == 'h' || k == 'H') hex = !hex;
        else if (k == 'a' || k == 'A') start = file;
        else if (more && (k == ' ' || k == 13 || k == 0xB4 || k == 'j')) {
            if (used != wanted) {
                next = start;
                if (fat_read(&next, g_app_io_buf, used) != (int32_t)used) {
                    ui_footer("Read failed. Press any key");
                    (void)sys_getchar();
                    break;
                }
            }
            start = next;
        }
    }
    ui_clear();
    ui_set_fullscreen(previous);
}

void documents_open(const char *path, const char *display, bool force_view) {
    fat_file_t f;
    if (fat_open(path, &f) != FAT_OK) {
        print_line("open: missing or unreadable file");
        return;
    }
#ifdef SATCHEL_MEDIA
    const char *ext = strrchr(display,'.');
    if (!force_view && ext && (doc_equal(ext,".mp3") || doc_equal(ext,".smj"))) {
        extern void media_play(fat_file_t *, bool);
        media_play(&f,doc_equal(ext,".mp3"));
        return;
    }
#endif
    document_action_t action = document_action(display, !force_view && app_settings_get()->edit_text);
    if (action == DOC_EDIT && f.size <= APP_READ_MAX) app_screen_edit(path);
    else view_file(path, f, action == DOC_HEX);
}

void app_open(const char *arg) {
    const char *name = skip_ws(arg);
    char path[256];
    if (!*name || strlen(name) + (*name == '/' ? 1 : strlen(sys_getcwd())+2) > sizeof path) {
        print_line("usage: open FILE (path up to 255 bytes)");
        return;
    }
    app_make_abs(name, path, sizeof path);
    documents_open(path, path, false);
}

void app_recent(const char *arg) {
    const char *cmd = skip_ws(arg);
    if (ci_eq(cmd, "clear")) {
        documents_clear();
        print_line("Recent list cleared");
        return;
    }
    if (!history || !history->count) {
        print_line("No recent documents");
        return;
    }
    int n = -1;
    if (!*cmd) {
        const char *labels[RECENT_LIMIT];
        for (int i=0; i<history->count; ++i) {
            size_t len = strlen(history->path[i]);
            labels[i] = history->path[i] + (len > 37 ? len-37 : 0);
        }
        n = ui_menu("Recent", "Open", labels, history->count, 0);
        ui_clear();
        if (n < 0) return;
    } else if (ci_eq(cmd, "list")) {
        for (int i=0; i<history->count; ++i) {
            sys_putchar((char)('1'+i));
            sys_putchar(' ');
            print_line(history->path[i]);
        }
        return;
    } else if (*cmd >= '1' && *cmd <= '6' && !cmd[1]) n = *cmd-'1';
    if (n < 0 || n >= history->count) {
        print_line("usage: recent [list|1-6|clear]");
        return;
    }
    char path[256];
    copy_cstr(path, sizeof path, history->path[n]);
    documents_open(path, path, false);
}
