// Opens every page of the real window (not connected, then connected) and checks nothing breaks:
// no crash, no ImGui assertion, no two widgets sharing one id, and every page says something.
#include "../t.h"
#include "uirig.h"
using namespace uirig;

static void walk(Ui& u, const char* what) {
    for (int i = 0; i < (int)Page::Count; i++) {
        Page p = (Page)i;
        if (p == Page::Owner && !u.st()["owner"]["visible"].asBool())
            continue;
        u.go(p);
        u.secs(0.6);
        CHECK_EQ(std::string(PageKey(u.page())), std::string(PageKey(p)));
        if (!u.has(std::string("nav.") + PageKey(p))) {
            std::printf("  (%s) sidebar entry for %s is missing\n", what, PageKey(p));
            tt::failures()++;
        }
        if (SeenText().size() < 3) {
            std::printf("  (%s) page %s drew almost nothing\n", what, PageKey(p));
            tt::failures()++;
        }
    }
    for (const std::string& d : u.dups) {
        std::printf("  (%s) two widgets share the id \"%s\"\n", what, d.c_str());
        tt::failures()++;
    }
}

TEST(ui_every_page_opens_before_connecting) {
    Ui u;
    u.run(5);
    walk(u, "not connected");
}

TEST(ui_every_page_opens_when_connected) {
    Ui u;
    u.r.ready();
    u.settle();
    walk(u, "connected");
}

TEST(ui_sidebar_navigates_by_click) {
    Ui u;
    u.run(5);
    for (const char* k : {"connect", "channels", "members", "settings", "license", "news", "updates",
                          "customize", "dashboard"}) {
        CHECK(u.click(std::string("nav.") + k));
        u.secs(0.4);
        CHECK_EQ(std::string(PageKey(u.page())), std::string(k));
    }
}
