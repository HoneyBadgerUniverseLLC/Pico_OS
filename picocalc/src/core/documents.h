#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#define RECENT_LIMIT 6
typedef struct {
    char path[RECENT_LIMIT][256];
    int count;
} recent_list_t;

typedef enum { DOC_VIEW, DOC_EDIT, DOC_HEX } document_action_t;

static inline bool doc_equal(const char *a, const char *b) {
    while (*a && *b) {
        char x = *a++, y = *b++;
        if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
        if (x != y) return false;
    }
    return *a == *b;
}

static inline void recent_touch(recent_list_t *list, const char *path) {
    if (!path || path[0] != '/' || !path[1] || strlen(path) >= sizeof list->path[0]) return;
    int i = 0;
    while (i < list->count && !doc_equal(list->path[i], path))
        ++i;
    if (!i && list->count) return;
    char copy[256];
    size_t bytes = strlen(path) + 1;
    memcpy(copy, path, bytes);
    if (i == list->count && list->count < RECENT_LIMIT) ++list->count;
    if (i == RECENT_LIMIT) --i;
    memmove(list->path + 1, list->path, (size_t)i * sizeof list->path[0]);
    memcpy(list->path[0], copy, bytes);
}

static inline document_action_t document_action(const char *path, bool edit_text) {
    const char *dot = strrchr(path, '.');
    if (!dot) return DOC_VIEW;
    static const char *const binary[] = {".bin",  ".mapp", ".bite", ".uf2", ".elf",
                                         ".bmp",  ".png",  ".wav",  ".zip", ".jpg",
                                         ".jpeg", ".gif",  ".pdf",  ".gz",  ".mp3"};
    static const char *const text[] = {".txt", ".bas", ".c",   ".h",  ".md",  ".cfg",  ".ini",
                                       ".fth", ".pil", ".csv", ".sh", ".log", ".json", ".asm"};
    for (size_t i = 0; i < sizeof binary / sizeof binary[0]; ++i)
        if (doc_equal(dot, binary[i])) return DOC_HEX;
    if (edit_text)
        for (size_t i = 0; i < sizeof text / sizeof text[0]; ++i)
            if (doc_equal(dot, text[i])) return DOC_EDIT;
    return DOC_VIEW;
}
