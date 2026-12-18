/*
 * test_main.c — entry point for the Satchel/OS host unit tests.
 */

#include <stdio.h>

#include "test_util.h"

int test_checks = 0;
int test_failures = 0;

void test_strutil(void);
void test_expr(void);
void test_shell_parse(void);
void test_path_util(void);
void test_fatname(void);
void test_simple_re(void);
void test_glob(void);
void test_textutil(void);
void test_lfn(void);
void test_history(void);
void test_workspace(void);
void test_documents(void);
void test_browser_page(void);
void test_text_buffer(void);
void test_fat(void);
void test_fat_recovery(void);
void test_apps_organizer(void);
void test_organizer(void);
void test_sprite(void);
void test_source_split(void);
void test_tinyc(void);
void test_basic(void);
void test_pilot(void);
void test_forth(void);
void test_app_editor(void);
void test_app_system(void);
void test_app_lifecycle(void);
void test_datetime(void);
void test_clockface(void);
void test_ramdisk(void);
void test_json(void);
void test_sha256(void);
void test_hb_life(void);
void test_mpkg(void);
void test_theme_file(void);
void test_mapp_image(void);
void test_gfx(void);
void test_mixer(void);
int test_launcher(void);
int test_onboarding(void);
void test_pinmap(void);
void test_i2cdetect(void);
void test_kbd_core(void);
void test_sd_core(void);
void test_profiles(void);
void test_volume(void);
void test_runstats(void);
void test_jobs(void);
void test_vt100(void);
void test_xmodem(void);
void test_workbench(void);
void test_probe_util(void);
void test_fuzz(void);
void test_net_readline(void);

int main(void) {
    RUN(test_strutil);
    RUN(test_expr);
    RUN(test_shell_parse);
    RUN(test_path_util);
    RUN(test_fatname);
    RUN(test_simple_re);
    RUN(test_glob);
    RUN(test_textutil);
    RUN(test_lfn);
    RUN(test_history);
    RUN(test_workspace);
    RUN(test_documents);
    RUN(test_browser_page);
    RUN(test_text_buffer);
    RUN(test_fat);
    RUN(test_fat_recovery);
    RUN(test_apps_organizer);
    RUN(test_organizer);
    RUN(test_sprite);
    RUN(test_source_split);
    RUN(test_tinyc);
    RUN(test_basic);
    RUN(test_pilot);
    RUN(test_forth);
    RUN(test_app_editor);
    RUN(test_app_system);
    RUN(test_app_lifecycle);
    RUN(test_datetime);
    RUN(test_clockface);
    RUN(test_ramdisk);
    RUN(test_json);
    RUN(test_sha256);
    RUN(test_hb_life);
    RUN(test_mpkg);
    RUN(test_theme_file);
    RUN(test_mapp_image);
    RUN(test_gfx);
    RUN(test_mixer);
    RUN(test_launcher);
    RUN(test_onboarding);
    RUN(test_pinmap);
    RUN(test_i2cdetect);
    RUN(test_kbd_core);
    RUN(test_sd_core);
    RUN(test_profiles);
    RUN(test_volume);
    RUN(test_runstats);
    RUN(test_jobs);
    RUN(test_vt100);
    RUN(test_xmodem);
    RUN(test_workbench);
    RUN(test_probe_util);
    RUN(test_fuzz);
    RUN(test_net_readline);

    printf("\n%d checks, %d failure(s)\n", test_checks, test_failures);
    return test_failures == 0 ? 0 : 1;
}
