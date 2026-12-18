/*
 * apps/app_editor.c — Line editor.
 */
#include "apps.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/app_internal.h"
#include "syscall.h"
#include "ui/ui.h"

typedef struct {
    char path[APP_TOKEN_MAX];
    char lines[EDIT_LINES_MAX][EDIT_LINE_MAX];
    int line_count;
    bool dirty;
} editor_state_t;
static editor_state_t g_editor;

static void editor_clear(editor_state_t *ed, const char *path) {
    memset(ed, 0, sizeof *ed);
    if (path && *path) app_make_abs(path, ed->path, sizeof ed->path);
}

static bool editor_load(editor_state_t *ed, const char *path) {
    char buf[APP_READ_MAX + 1];
    editor_clear(ed, path);

    fat_file_t f;
    fat_result_t result = fat_open(ed->path, &f);
    if (result == FAT_ERR_NOTFOUND) return true;
    if (result != FAT_OK) {
        ui_error("edit", "cannot open file");
        return false;
    }
    if (f.size > APP_READ_MAX) {
        ui_error("edit", "file is too large for the editor; use pager or hexedit");
        return false;
    }

    int n = f.size ? fat_read(&f, buf, f.size) : 0;
    if (n < 0 || (uint32_t)n != f.size || memchr(buf, 0, (size_t)n)) {
        ui_error("edit", "incomplete read or binary file");
        return false;
    }
    buf[n] = '\0';

    const char *p = buf;
    while (*p && ed->line_count < EDIT_LINES_MAX) {
        const char *start = p;
        while (*p && *p != '\n') p++;
        size_t len = (size_t)(p - start);
        if (len > 0 && start[len - 1] == '\r') len--;
        if (len >= EDIT_LINE_MAX) {
            char msg[72];
            snprintf(msg, sizeof msg, "line %d is longer than %d characters",
                     ed->line_count + 1, EDIT_LINE_MAX - 1);
            ui_error("edit", msg);
            return false;
        }
        memcpy(ed->lines[ed->line_count], start, len);
        ed->lines[ed->line_count][len] = '\0';
        ed->line_count++;
        if (*p == '\n') p++;
        if (*p == '\0' && n > 0 && buf[n - 1] == '\n' && ed->line_count < EDIT_LINES_MAX) {
            ed->lines[ed->line_count][0] = '\0';
            ed->line_count++;
        }
    }
    if (*p) {
        char msg[64];
        snprintf(msg, sizeof msg, "file has more than %d lines", EDIT_LINES_MAX);
        ui_error("edit", msg);
        return false;
    }
    return true;
}

static void editor_status(editor_state_t *ed) {
    char out[160];
    const char *path = ed->path[0] ? ed->path : "(unnamed)";
    snprintf(out, sizeof out, "%.100s  |  %d lines  |  %s",
             path, ed->line_count, ed->dirty ? "modified" : "saved");
    ui_line(ed->dirty ? UI_WARNING : UI_MUTED, out);
}

static bool stepping;

// The source stays in the editor. Interpreters receive a separate working copy.
static void show_source(const char *s) {
    while (*s) {
        if (!strncmp(s,"//",2) || !strncmp(s,"REM ",4) || !strncmp(s,"\\ ",2)) {
            ui_print(UI_MUTED,s);break;
        }
        const char *start=s;
        ui_role_t color=UI_TEXT;
        if (*s=='"') {
            color=UI_SUCCESS;
            ++s;
            while(*s && *s!='"')++s;
            if(*s)++s;
        } else if (*s>='0' && *s<='9') {
            color=UI_WARNING;
            while(*s>='0' && *s<='9')++s;
        } else if (s[1]==':' && *s>='A' && *s<='Z') {
            color=UI_ACCENT;s+=2;
        } else {
            while((*s>='a' && *s<='z') || (*s>='A' && *s<='Z') || *s=='_')++s;
            if(s==start)++s;
            else {
                const char *const keys[]={"if","then","else","print","goto","gosub","return",
                    "int","while","for","next","end","dup","drop","swap","loop","do"};
                char word[12];
                size_t len=(size_t)(s-start);
                if(len<sizeof word) {
                    memcpy(word,start,len); word[len]=0;
                    for(size_t k=0;k<sizeof keys/sizeof keys[0];k++)
                        if(ci_eq(keys[k],word)){color=UI_ACCENT;break;}
                }
            }
        }
        ui_printf(color,"%.*s",(int)(s-start),start);
    }
    sys_putchar('\n');
}

bool editor_step(unsigned line,const char *source) {
    if(!stepping)return true;
    ui_printf(UI_ACCENT,"[%u] ",line);
    show_source(source);
    char command[16];
    if(app_read_line("Enter next, C run, Q stop> ",command,sizeof command)<0 ||
       ci_eq(command,"q")) {
        print_line("Stopped");
        return false;
    }
    if(ci_eq(command,"c"))stepping=false;
    return true;
}

static void editor_list(editor_state_t *ed, int start, int count) {
    if (ed->line_count == 0) {
        print_line("(empty buffer)");
        return;
    }

    if (start < 1) start = 1;
    if (count < 1) count = ed->line_count;
    if (start > ed->line_count) return;
    if (count > ed->line_count) count=ed->line_count;
    int end = start + count - 1;
    if (end > ed->line_count) end = ed->line_count;

    for (int i = start - 1; i < end; i++) {
        ui_printf(UI_MUTED, "%4d  ", i + 1);
        show_source(ed->lines[i]);
    }
}

static void editor_find(editor_state_t *ed, const char *needle) {
    const char *term = skip_ws(needle);
    if (!*term) {
        print_line("usage: find TEXT");
        return;
    }

    int hits = 0;
    for (int i = 0; i < ed->line_count; i++) {
        if (str_contains_ci(ed->lines[i], term)) {
            ui_printf(UI_ACCENT, "%4d  ", i + 1);
            print_line(ed->lines[i]);
            hits++;
        }
    }
    if (hits == 0) print_line("edit: no matches");
}

static bool editor_insert_line(editor_state_t *ed, int pos, const char *text) {
    if (pos < 0) pos = 0;
    if (pos > ed->line_count) pos = ed->line_count;
    if (ed->line_count >= EDIT_LINES_MAX) {
        print_line("edit: buffer full");
        return false;
    }
    if (pos < ed->line_count) {
        memmove(&ed->lines[pos + 1], &ed->lines[pos],
                (size_t)(ed->line_count - pos) * sizeof ed->lines[0]);
    }
    if (pos >= EDIT_LINES_MAX) pos = EDIT_LINES_MAX - 1;
    /* pos is clamped to [0, EDIT_LINES_MAX) above. */
    copy_cstr(ed->lines[pos], EDIT_LINE_MAX, text ? text : "");  // NOLINT(clang-analyzer-security.ArrayBound)
    ed->line_count++;
    ed->dirty = true;
    return true;
}

static bool editor_save(editor_state_t *ed, const char *destination) {
    /* Serialise the buffer and write it atomically. fat_create() refuses to
       overwrite an existing file, and appending directly after truncation
       would destroy the previous file if a later write failed, so build the
       whole document in one buffer and let fat_write_atomic() replace the
       destination only after the temporary copy is complete. */
    size_t total = 0;
    for (int i = 0; i < ed->line_count; i++) {
        total += strlen(ed->lines[i]);
        if (i + 1 < ed->line_count) total += 1; /* newline separator */
    }

    uint8_t *buf = (uint8_t *)malloc(total + 1);
    if (!buf) {
        ui_error("edit", "out of memory while saving");
        return false;
    }

    size_t off = 0;
    for (int i = 0; i < ed->line_count; i++) {
        size_t len = strlen(ed->lines[i]);
        /* Defensive: the write loop must mirror the size pass exactly. */
        if (off + len > total) {
            free(buf);
            ui_error("edit", "save failed");
            return false;
        }
        if (len > 0) {
            memcpy(buf + off, ed->lines[i], len);
            off += len;
        }
        if (i + 1 < ed->line_count) {
            if (off >= total) {
                free(buf);
                ui_error("edit", "save failed");
                return false;
            }
            buf[off++] = '\n';
        }
    }

    int rc = sys_fwrite(destination, buf, (uint32_t)total);
    free(buf);

    if (rc < 0) {
        ui_error("edit", "save failed");
        return false;
    }

    if (destination != ed->path) snprintf(ed->path, sizeof ed->path, "%s", destination);
    ed->dirty = false;
    char out[APP_TOKEN_MAX + 32];
    snprintf(out, sizeof out, "saved %s (%d lines)", ed->path, ed->line_count);
    ui_ok(out);
    ui_notify("file saved");
    return true;
}

/* Serialise a separate copy for the selected interpreter. The joined source uses the
   shared APP_READ_MAX+1 scratch arena; the line editor can hold more text
   than one run, so refuse before that arena would overflow. */
static void editor_run(editor_state_t *ed, const char *language) {
    size_t off = 0;
    for (int i = 0; i < ed->line_count; i++) {
        size_t len = strlen(ed->lines[i]);
        bool more = i + 1 < ed->line_count;
        if (len + (more ? 1U : 0U) >= sizeof g_app_io_buf - off) {
            ui_error("run", "program exceeds the editor size limit");
            return;
        }
        memcpy(g_app_io_buf + off, ed->lines[i], len);
        off += len;
        if (more) g_app_io_buf[off++] = '\n';
    }
    g_app_io_buf[off] = 0;
    if (off == 0) {
        print_line("edit: nothing to run");
        return;
    }
    if (ed->path[0]) ui_title(ed->path);
    char *source=(char *)g_app_io_buf;
    if (ci_eq(language,"basic")) app_basic_source(source);
    else if (ci_eq(language,"forth")) app_forth_source(source);
    else if (ci_eq(language,"pilot")) app_pilot_source(source);
    else if (!*language || ci_eq(language,"tcc") || ci_eq(language,"c")) app_tinyc_source(source);
    else print_line("run [basic|forth|pilot|tcc]");
}

static void editor_append_mode(editor_state_t *ed) {
    print_line("append mode: enter lines, single '.' to finish");
    while (ed->line_count < EDIT_LINES_MAX) {
        char line[EDIT_LINE_MAX];
        if (app_read_line("+ ", line, sizeof line) < 0) break;
        rtrim_in_place(line);
        if (strcmp(line, ".") == 0) break;
        editor_insert_line(ed, ed->line_count, line);
    }
}

void app_edit(const char *arg) {
    char path[APP_TOKEN_MAX];
    const char *rest = next_token(arg, path, sizeof path);
    if (!strcmp(path, "-f")) {
        app_screen_edit(skip_ws(rest));
        return;
    }
    if (!*path) {
        print_line("usage: edit FILE");
        return;
    }

    if (!editor_load(&g_editor, path)) return;
    if (g_editor.path[0] == '\0') app_make_abs(path, g_editor.path, sizeof g_editor.path);

    app_draw_header("Edit");
    print_line("Satchel/OS line editor");
    print_line("Commands: status, list, append, ins, set, del, find, run, step, save, saveas, quit");
    editor_status(&g_editor);

    while (1) {
        char line[APP_TOKEN_MAX];
        char cmd[APP_TOKEN_MAX];
        if (app_read_line("edit> ", line, sizeof line) < 0) break;
        rtrim_in_place(line);
        const char *s = next_token(line, cmd, sizeof cmd);
        s = skip_ws(s);

        if (!*cmd) continue;
        if (ci_eq(cmd, "help")) {
            print_line("status              show file path and state");
            print_line("list [S] [N]        show all or a range of lines");
            print_line("append              multi-line append mode");
            print_line("append TEXT         append one line");
            print_line("ins N TEXT          insert before line N");
            print_line("set N TEXT          replace line N");
            print_line("del N               delete line N");
            print_line("find TEXT           search for text in the buffer");
            print_line("step [basic|forth|pilot|tcc]");
            print_line("run [basic|forth|pilot|tcc]  default Tiny C");
            print_line("save                write file to disk");
            print_line("saveas PATH         write to a different file");
            print_line("quit                leave; prompts if unsaved");
            print_line("quit!               leave and discard changes");
        } else if (ci_eq(cmd, "status") || ci_eq(cmd, "info")) {
            editor_status(&g_editor);
        } else if (ci_eq(cmd, "list") || ci_eq(cmd, "view")) {
            char start_tok[16];
            char count_tok[16];
            int start = 1;
            int count = g_editor.line_count;
            if (*s) {
                s = next_token(s, start_tok, sizeof start_tok);
                next_token(s, count_tok, sizeof count_tok);
                if (*start_tok) start = atoi(start_tok);
                if (*count_tok) count = atoi(count_tok);
            }
            editor_list(&g_editor, start, count);
        } else if (ci_eq(cmd, "append") || ci_eq(cmd, "a")) {
            if (*s) editor_insert_line(&g_editor, g_editor.line_count, s);
            else editor_append_mode(&g_editor);
        } else if (ci_eq(cmd, "ins") || ci_eq(cmd, "insert")) {
            char numtok[16];
            s = next_token(s, numtok, sizeof numtok);
            int line_no = atoi(numtok);
            if (line_no < 1 || !*s) {
                print_line("usage: ins N TEXT");
            } else {
                editor_insert_line(&g_editor, line_no - 1, skip_ws(s));
            }
        } else if (ci_eq(cmd, "set")) {
            char numtok[16];
            s = next_token(s, numtok, sizeof numtok);
            int line_no = atoi(numtok);
            if (line_no < 1 || line_no > g_editor.line_count || !*s) {
                print_line("usage: set N TEXT");
            } else {
                copy_cstr(g_editor.lines[line_no - 1], EDIT_LINE_MAX, skip_ws(s));
                g_editor.dirty = true;
            }
        } else if (ci_eq(cmd, "del") || ci_eq(cmd, "delete")) {
            int line_no = atoi(s);
            if (line_no < 1 || line_no > g_editor.line_count) {
                print_line("usage: del N");
            } else {
                memmove(&g_editor.lines[line_no - 1], &g_editor.lines[line_no],
                        (size_t)(g_editor.line_count - line_no) * sizeof g_editor.lines[0]);
                g_editor.line_count--;
                g_editor.dirty = true;
            }
        } else if (ci_eq(cmd, "find") || ci_eq(cmd, "grep")) {
            editor_find(&g_editor, s);
        } else if (ci_eq(cmd, "run") || ci_eq(cmd, "tcc") || ci_eq(cmd,"step")) {
            stepping=ci_eq(cmd,"step");
            editor_run(&g_editor, ci_eq(cmd,"tcc") ? "tcc" : s);
            stepping=false;
        } else if (ci_eq(cmd, "saveas")) {
            char newpath[APP_TOKEN_MAX];
            next_token(s, newpath, sizeof newpath);
            if (!*newpath) {
                print_line("usage: saveas PATH");
            } else {
                char destination[APP_TOKEN_MAX];
                app_make_abs(newpath, destination, sizeof destination);
                editor_save(&g_editor, destination);
            }
        } else if (ci_eq(cmd, "save") || ci_eq(cmd, "write") || ci_eq(cmd, "w")) {
            editor_save(&g_editor, g_editor.path);
        } else if (ci_eq(cmd, "quit!") || ci_eq(cmd, "q!")) {
            break;
        } else if (ci_eq(cmd, "quit") || ci_eq(cmd, "exit") || ci_eq(cmd, "q")) {
            if (!g_editor.dirty) break;
            /* A single-key choice beats requiring '!' on a handheld keyboard. */
            print_line("unsaved changes: S save, D discard, C cancel");
            int key = sys_getchar();
            if (key == 's' || key == 'S') {
                if (editor_save(&g_editor, g_editor.path)) break;
            } else if (key == 'd' || key == 'D') {
                break;
            } else {
                print_line("edit: cancelled");
            }
        } else {
            print_line("edit: unknown command (type help)");
        }
    }
}
