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

#include <stdlib.h>
void copy_cancel(copy_job_t *job) {
    free(job->data);
    *job = (copy_job_t){0};
}
fat_result_t copy_begin(copy_job_t *job, const char *src, const char *dest) {
    if (job->data) return FAT_ERR_EXISTS;
    if (!*dest || strlen(dest) >= sizeof job->dest) return FAT_ERR_NAMETOOLONG;
    fat_file_t f;
    fat_result_t r = fat_open(dest, &f);
    if (r != FAT_ERR_NOTFOUND) return r == FAT_OK ? FAT_ERR_EXISTS : r;
    r = fat_open(src, &f);
    if (r != FAT_OK) return r;
    if (f.size > COPY_LIMIT) return FAT_ERR_UNSUPPORTED;
    uint8_t *buf = malloc(f.size ? f.size : 1);
    if (!buf) return FAT_ERR_NOSPC;
    *job = (copy_job_t){.data = buf, .file = f, .generation = fat_generation()};
    memcpy(job->dest, dest, strlen(dest) + 1);
    return FAT_OK;
}
// One sector per shell turn. Never leave a partial destination on cancellation.
// The final new-file create is synchronous and refuses replacements.
fat_result_t copy_tick(copy_job_t *job) {
    if (!job->data) return FAT_ERR_NOTFOUND;
    if (job->paused) return FAT_OK;
    fat_result_t r = FAT_ERR_IO;
    if (job->generation == fat_generation()) {
        uint32_t n = job->file.size - job->offset;
        if (n) {
            if (n > 512) n = 512;
            if (fat_read(&job->file, job->data + job->offset, n) == (int32_t)n) {
                job->offset += n;
                return FAT_OK;
            }
        } else {
            r = fat_create(job->dest, job->data, job->offset);
        }
    }
    copy_cancel(job);
    return r;
}
