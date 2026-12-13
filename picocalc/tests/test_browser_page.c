#include "core/browser_page.h"
#include "test_util.h"

void test_browser_page(void) {
    CHECK_EQ(browser_index(0, 0, 0), -1);
    CHECK_EQ(browser_index(0, 1, 3), -1);
    CHECK_EQ(browser_index(1, 1, 3), 0);
    CHECK_EQ(browser_index(3, 1, 3), 2);
    CHECK_EQ(browser_index(4, 1, 3), -1);
    const unsigned sizes[] = {0, 1, 63, 64, 65, 128, 129, 513};
    for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        browser_page_t page = {0};
        unsigned expected = 0;
        do {
            page.seen = 0;
            unsigned retained = 0;
            for (unsigned j = 0; j < sizes[i]; ++j) {
                if (browser_accept(&page, 64)) {
                    CHECK_EQ(j, expected);
                    expected++;
                    retained++;
                }
            }
            CHECK(retained <= 64);
        } while (browser_step(&page, 64, 1));
        CHECK_EQ(expected, sizes[i]);
        while (browser_step(&page, 64, -1))
            CHECK(page.offset < sizes[i]);
        CHECK_EQ(page.offset, 0);
    }
}
