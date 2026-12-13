#include "apps/app_internal.h"
#include "fat.h"
#include "mock_apps.h"
#include "test_sd.h"
#include "test_util.h"
#include <string.h>

void test_pilot(void) {
    mock_apps_reset();
    app_pilot("-demo");
    CHECK(strstr(mock_apps_output(), "6 TIMES 7 IS 42") != NULL);
    mock_apps_reset();
    mock_apps_push_line("A:$A");
    mock_apps_push_line("T:HELLO $A");
    mock_apps_push_line("/run");
    mock_apps_push_line("FREDDIE");
    mock_apps_push_line("/quit");
    app_pilot("");
    CHECK(strstr(mock_apps_output(), "HELLO FREDDIE") != NULL);
    test_sd_format();
    CHECK_EQ(fat_mount(), FAT_OK);
    mock_apps_reset();
    const char program[] = "C:A=7*6\r\nT:RESULT #A\nE:";
    CHECK_EQ(fat_create("/TEST.PIL", (const uint8_t *)program, sizeof program - 1), FAT_OK);
    app_pilot("/TEST.PIL");
    CHECK(strstr(mock_apps_output(), "RESULT 42") != NULL);
}
