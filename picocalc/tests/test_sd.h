#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Reset the in-memory FAT16 card used by the host tests. */
void test_sd_format(void);

/* Make root-directory reads fail, as if the card was removed mid-command. */
void test_sd_offline(bool offline);
void test_sd_fail_reads(bool enabled);

/* Refuse card writes while enabled. */
void test_sd_fail_writes(bool enabled);

/* Disposable image control used by the FAT recovery fixtures. */
uint8_t *test_sd_resize(uint32_t sectors);
uint32_t test_sd_sectors(void);
uint32_t test_sd_size_bytes(void);
void test_sd_copy_out(uint8_t *dst);
void test_sd_copy_in(const uint8_t *src);
uint8_t *test_sd_sector(uint32_t lba);
void test_sd_budget(int64_t successful_writes);
void test_sd_reset_counters(void);
uint32_t test_sd_writes_done(void);
uint32_t test_sd_write_attempts(void);
bool test_sd_write_lba(uint32_t index, uint32_t *lba);
