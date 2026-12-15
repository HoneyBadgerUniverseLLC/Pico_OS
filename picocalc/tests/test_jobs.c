// SPDX-License-Identifier: GPL-3.0-only
#include "core/jobs.h"
#include "test_util.h"
#include <string.h>
void test_jobs(void) {
    job_queue_t q = {0};
    reminder_t out;
    CHECK(!job_remind(&q, 0, 0, "x"));
    CHECK(!job_remind(&q, 0, 86401, "x"));
    CHECK(!job_remind(&q, 0, 1, ""));
    char msg[JOB_MESSAGE + 1];
    memset(msg, 'a', JOB_MESSAGE);
    msg[JOB_MESSAGE] = 0;
    CHECK(!job_remind(&q, 0, 1, msg));
    CHECK_EQ(job_remind(&q, UINT32_MAX - 499, 1, "wrap"), 1);
    CHECK(!job_take_due(&q, 499, &out));
    CHECK(job_take_due(&q, 500, &out));
    CHECK_EQ(strcmp(out.message, "wrap"), 0);
    CHECK(!job_take_due(&q, 500, &out));
    q = (job_queue_t){0};
    for (unsigned i = 1; i <= JOB_CAPACITY; i++)
        CHECK_EQ(job_remind(&q, 0, 1, "old"), i);
    CHECK(!job_remind(&q, 0, 1, "overflow"));
    CHECK(job_take_due(&q, 1000, &out));
    CHECK_EQ(out.id, 1);
    q.next_id = UINT32_MAX;
    CHECK_EQ(job_remind(&q, 1000, 1, "new"), 1);
    CHECK(job_take_due(&q, 2000, &out));
    CHECK_EQ(out.id, 2);
    CHECK(job_cancel(&q, 1));
    CHECK(!job_cancel(&q, 1));
    CHECK(!job_cancel(&q, 0));
    for (unsigned i = 3; i <= JOB_CAPACITY; i++) {
        CHECK(job_take_due(&q, 2000, &out));
        CHECK_EQ(out.id, i);
    }
    CHECK(!job_take_due(&q, 2000, &out));
}
