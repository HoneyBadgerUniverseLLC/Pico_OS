#include "core/clockface.h"
#include "test_util.h"

#include <string.h>

static void check_hms(uint32_t ms, const char *want) {
    char out[16];
    clockface_hms(ms, out, sizeof out);
    CHECK_STR_EQ(out, want);
}

static void check_elapsed(uint32_t ms, const char *want) {
    char out[16];
    clockface_elapsed(ms, out, sizeof out);
    CHECK_STR_EQ(out, want);
}

static void check_countdown(uint32_t seconds, const char *want) {
    char out[16];
    clockface_countdown(seconds, out, sizeof out);
    CHECK_STR_EQ(out, want);
}

void test_clockface(void) {
    check_hms(0, "00:00:00");
    check_hms(999, "00:00:00");
    check_hms(1000, "00:00:01");
    check_hms(59999, "00:00:59");
    check_hms(60000, "00:01:00");
    check_hms(3599000, "00:59:59");
    check_hms(3600000, "01:00:00");
    check_hms(86399000, "23:59:59");
    check_hms(86400000, "00:00:00");
    check_hms(90061001U, "01:01:01");

    check_elapsed(0, "00:00.000");
    check_elapsed(1, "00:00.001");
    check_elapsed(999, "00:00.999");
    check_elapsed(1234, "00:01.234");
    check_elapsed(59999, "00:59.999");
    check_elapsed(60000, "01:00.000");
    check_elapsed(3600000, "60:00.000");
    check_elapsed(6000000, "100:00.000");

    check_countdown(0, "00:00");
    check_countdown(59, "00:59");
    check_countdown(60, "01:00");
    check_countdown(1500, "25:00");
    check_countdown(3599, "59:59");

    char battery[8];
    CHECK_STR_EQ(clockface_battery(-1, battery, sizeof battery), "n/a");
    CHECK_STR_EQ(clockface_battery(0, battery, sizeof battery), "0%");
    CHECK_STR_EQ(clockface_battery(82, battery, sizeof battery), "82%");
    CHECK_STR_EQ(clockface_battery(100, battery, sizeof battery), "100%");
    CHECK_STR_EQ(clockface_battery(101, battery, sizeof battery), "n/a");

    char status[24];
    clockface_status(82, 754000, status, sizeof status);
    CHECK_STR_EQ(status, "82%  00:12:34");
    clockface_status(-1, 0, status, sizeof status);
    CHECK_STR_EQ(status, "n/a  00:00:00");

    /* Small buffers truncate instead of overflowing. */
    char small[4];
    clockface_hms(3600000, small, sizeof small);
    CHECK_EQ(strlen(small), 3);
    char one[1];
    clockface_elapsed(1234, one, sizeof one);
    CHECK_EQ(one[0], '\0');
    clockface_hms(0, NULL, 8);
    CHECK_STR_EQ(clockface_battery(50, NULL, 8), "");
}
