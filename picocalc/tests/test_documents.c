#include "core/documents.h"
#include "test_util.h"

void test_documents(void) {
    recent_list_t list = {0};
    recent_touch(&list, "relative");
    recent_touch(&list, "/");
    CHECK_EQ(list.count, 0);
    for (char c = 'a'; c <= 'h'; ++c) {
        char path[] = "/a.txt";
        path[1] = c;
        recent_touch(&list, path);
    }
    CHECK_EQ(list.count, 6);
    CHECK_STR_EQ(list.path[0], "/h.txt");
    CHECK_STR_EQ(list.path[5], "/c.txt");
    recent_touch(&list, "/E.TXT");
    CHECK_EQ(list.count, 6);
    CHECK_STR_EQ(list.path[0], "/E.TXT");
    CHECK_STR_EQ(list.path[1], "/h.txt");
    CHECK_STR_EQ(list.path[5], "/c.txt");
    recent_touch(&list, list.path[5]);
    CHECK_STR_EQ(list.path[0], "/c.txt");
    char huge[257];
    memset(huge, 'x', sizeof huge);
    huge[0] = '/';
    huge[256] = 0;
    recent_touch(&list, huge);
    CHECK_STR_EQ(list.path[0], "/c.txt");
    const char *const binary[] = {"x.JPG", "x.jpeg", "x.gif", "x.Pdf", "x.tar.gz", "x.mp3"};
    for (size_t i = 0; i < sizeof binary / sizeof binary[0]; ++i) {
        CHECK_EQ(document_action(binary[i], true), DOC_HEX);
        CHECK_EQ(document_action(binary[i], false), DOC_HEX);
    }
    const char *const sources[] = {"x.sh", "x.LOG", "x.Json", "x.asm"};
    for (size_t i = 0; i < sizeof sources / sizeof sources[0]; ++i) {
        CHECK_EQ(document_action(sources[i], true), DOC_EDIT);
        CHECK_EQ(document_action(sources[i], false), DOC_VIEW);
    }
    CHECK_EQ(document_action("/app.MaPp", true), DOC_HEX);
    CHECK_EQ(document_action("/a.bas", false), DOC_VIEW);
    CHECK_EQ(document_action("/a.bas", true), DOC_EDIT);
    CHECK_EQ(document_action("/a.bas/README", true), DOC_VIEW);
    CHECK_EQ(document_action("/a.bas.bin", true), DOC_HEX);
    CHECK_EQ(document_action("/test.txt.bak", true), DOC_VIEW);
    CHECK_EQ(document_action("/a file.Txt", true), DOC_EDIT);
    CHECK_EQ(document_action("/a.BITE", false), DOC_HEX);
}
