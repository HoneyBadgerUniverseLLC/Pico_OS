#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Count every entry, retaining only one bounded window of the FAT listing. */
typedef struct {
    uint32_t offset;
    uint32_t seen;
} browser_page_t;

static inline bool browser_accept(browser_page_t *page, unsigned limit) {
    uint32_t index = page->seen++;
    return index >= page->offset && index - page->offset < limit;
}

static inline bool browser_step(browser_page_t *page, unsigned limit, int direction) {
    if (direction < 0) {
        if (page->offset < limit) return false;
        page->offset -= limit;
    } else {
        if (page->seen <= page->offset || page->seen - page->offset <= limit) return false;
        page->offset += limit;
    }
    return true;
}

static inline int browser_index(int selected, int base, int count) {
    return selected >= base && selected - base < count ? selected - base : -1;
}
