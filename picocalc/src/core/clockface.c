#include "core/clockface.h"

#include <stdio.h>

void clockface_hms(uint32_t ms, char *out, size_t cap) {
    if (!out || cap == 0) return;
    uint32_t seconds = ms / 1000U;
    snprintf(out, cap, "%02lu:%02lu:%02lu", (unsigned long)((seconds / 3600U) % 24U),
             (unsigned long)((seconds / 60U) % 60U), (unsigned long)(seconds % 60U));
}

void clockface_elapsed(uint32_t ms, char *out, size_t cap) {
    if (!out || cap == 0) return;
    snprintf(out, cap, "%02lu:%02lu.%03lu", (unsigned long)(ms / 60000U),
             (unsigned long)((ms / 1000U) % 60U), (unsigned long)(ms % 1000U));
}

void clockface_countdown(uint32_t seconds, char *out, size_t cap) {
    if (!out || cap == 0) return;
    snprintf(out, cap, "%02lu:%02lu", (unsigned long)(seconds / 60U),
             (unsigned long)(seconds % 60U));
}

const char *clockface_battery(int percent, char *out, size_t cap) {
    if (!out || cap == 0) return "";
    if (percent < 0 || percent > 100) {
        snprintf(out, cap, "n/a");
        return out;
    }
    snprintf(out, cap, "%d%%", percent);
    return out;
}

void clockface_status(int percent, uint32_t ms, char *out, size_t cap) {
    if (!out || cap == 0) return;
    char battery[8];
    char hms[16];
    clockface_battery(percent, battery, sizeof battery);
    clockface_hms(ms, hms, sizeof hms);
    snprintf(out, cap, "%s  %s", battery, hms);
}
