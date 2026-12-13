#pragma once
#include <stdbool.h>

/* Reset the in-memory FAT16 card used by the host tests. */
void test_sd_format(void);

/* Make root-directory reads fail, as if the card was removed mid-command. */
void test_sd_fail_reads(bool enabled);

/* Refuse card writes while enabled. */
void test_sd_fail_writes(bool enabled);
