// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define JOB_CAPACITY 8
#define JOB_MESSAGE 48
typedef struct {
    uint32_t id, due;
    char message[JOB_MESSAGE];
} reminder_t;
typedef struct {
    reminder_t slots[JOB_CAPACITY];
    uint32_t next_id;
    unsigned cursor;
} job_queue_t;

uint32_t job_remind(job_queue_t *q, uint32_t now, uint32_t seconds, const char *message);
bool job_cancel(job_queue_t *q, uint32_t id);
bool job_take_due(job_queue_t *q, uint32_t now, reminder_t *out);

#include "../fat.h"
#define COPY_LIMIT 16384u
typedef struct {
    fat_file_t file;
    uint8_t *data;
    uint32_t generation, offset;
    char dest[256];
    bool paused;
} copy_job_t;
fat_result_t copy_begin(copy_job_t *job, const char *src, const char *dest);
fat_result_t copy_tick(copy_job_t *job);
void copy_cancel(copy_job_t *job);
