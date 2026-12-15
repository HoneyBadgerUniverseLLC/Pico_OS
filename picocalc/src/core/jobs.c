// SPDX-License-Identifier: GPL-3.0-only
#include "core/jobs.h"
#include <string.h>

static reminder_t *find_job(job_queue_t *q, uint32_t id) {
    for (unsigned i = 0; i < JOB_CAPACITY; i++)
        if (q->slots[i].id == id) return &q->slots[i];
    return NULL;
}

uint32_t job_remind(job_queue_t *q, uint32_t now, uint32_t seconds, const char *message) {
    if (!q || !seconds || seconds > 86400 || !message || !*message ||
        strlen(message) >= JOB_MESSAGE)
        return 0;
    reminder_t *slot = find_job(q, 0);
    if (!slot) return 0;
    do {
        ++q->next_id;
    } while (!q->next_id || find_job(q, q->next_id));
    slot->id = q->next_id;
    slot->due = now + seconds * 1000u;
    memcpy(slot->message, message, strlen(message) + 1);
    return slot->id;
}

bool job_cancel(job_queue_t *q, uint32_t id) {
    if (!q || !id) return false;
    reminder_t *slot = find_job(q, id);
    if (!slot) return false;
    *slot = (reminder_t){0};
    return true;
}

// One event per poll. Rotate the starting slot so reuse cannot starve older jobs.
bool job_take_due(job_queue_t *q, uint32_t now, reminder_t *out) {
    if (!q || !out) return false;
    for (unsigned i = 0; i < JOB_CAPACITY; i++) {
        unsigned n = (q->cursor + i) % JOB_CAPACITY;
        reminder_t *slot = &q->slots[n];
        if (!slot->id || now - slot->due > INT32_MAX) continue;
        *out = *slot;
        *slot = (reminder_t){0};
        q->cursor = (n + 1) % JOB_CAPACITY;
        return true;
    }
    return false;
}
