// pages.cpp - finds the page object for a Page
#include "pages.h"
#include "kit.h"

namespace vg {
namespace {
// should never be seen; keeps the window alive if a page is ever forgotten
struct Missing : PageBase {
    Page p;

    explicit Missing(Page pg) : p(pg) {}

    void Draw(App&) override { ui::Title(PageKey(p), "This page isn't available."); }
};
}  // namespace

std::unique_ptr<PageBase> MakePage(Page p) {
    std::unique_ptr<PageBase> r;
    if (!r)
        r = MakeRestorePage(p);
    if (!r)
        r = MakeModPage(p);
    if (!r)
        r = MakeModulePage(p);
    if (!r)
        r = MakeFunPage(p);
    if (!r)
        r = MakeSrvPage(p);
    if (!r)
        r = MakeBotPage(p);
    if (!r)
        r = MakeAppPage(p);
    if (!r)
        r = MakeInfoPage(p);
    if (!r)
        r.reset(new Missing(p));
    return r;
}
}  // namespace vg
