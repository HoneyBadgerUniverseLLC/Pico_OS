// SPDX-License-Identifier: GPL-3.0-only
// Compile the production loader against the disposable FAT fixture.
#define SATCHEL_PROFILE_FIXTURE
#include "apps/app_settings.c"
#include "mock_apps.h"
#include "test_sd.h"
#include "test_util.h"

void test_profiles(void) {
    mock_apps_reset();
    test_sd_format();
    CHECK_EQ(fat_mount(), FAT_OK);
    settings_reset_defaults();
    CHECK(!settings_load(false));
    CHECK_EQ(g_settings.backlight, 128);
    // 3.1 and 3.2 use the same keys and different comment banners.
    const char *headers[] = {"Pico/OS", "Satchel/OS"};
    for (int i = 0; i < 2; ++i) {
        char fixture[512], after[512];
        int n = snprintf(fixture, sizeof fixture,
                         "# %s "
                         "settings\nNAME=Desk\nBACKLIGHT=96\nHOME=/\nNOTES=/"
                         "DOC.TXT\nSTARTUP=none\nAUTORUN=none\nTHEME=noir\nNUMBERS=on\nPREVIEW="
                         "off\nTEXT=edit\nRECENT=off\nRECOVERY=on\n",
                         headers[i]);
        CHECK_EQ(fat_write_atomic("/SETTINGS.CFG", (uint8_t *)fixture, n), FAT_OK);
        CHECK(settings_load(false));
        CHECK_EQ(g_settings.backlight, 96);
        CHECK_STR_EQ(g_settings.device_name, "Desk");
        CHECK_STR_EQ(g_settings.notes_path, "/DOC.TXT");
        CHECK(g_settings.edit_text && g_settings.recovery && !g_settings.track_recent);
        CHECK(!g_settings.autorun_path[0] && !g_settings.startup_app[0]);
        fat_file_t file;
        CHECK_EQ(fat_open("/SETTINGS.CFG", &file), FAT_OK);
        CHECK_EQ(fat_read(&file, after, sizeof after), n);
        CHECK(!memcmp(fixture, after, n));
    }
    const char bad[] = "BACKLIGHT=nonsense\nBACKLIGHT=99999999999999999999\nNAME=Bad\\name\n";
    CHECK_EQ(fat_write_atomic("/SETTINGS.CFG", (const uint8_t *)bad, sizeof bad - 1), FAT_OK);
    CHECK(settings_load(false));
    CHECK_EQ(g_settings.backlight, 128);
    CHECK_STR_EQ(g_settings.device_name, "PicoCalc");
    CHECK_EQ(fat_write_atomic("/SETTINGS.CFG", (const uint8_t *)bad, sizeof bad), FAT_OK);
    CHECK(!settings_load(false));
    CHECK(settings_read_failed);
}
