// ctl_account.cpp - the "who is using Vanguard" actions (see accounts.h).
#include "controller_impl.h"

namespace vg {

using Impl = Controller::Impl;

Json Controller::Impl::accountView() {
    Json v = accounts->state();
    bool nobody = !v["discord"].isObj() && !v["google"].isObj();
    v["ask"] = c.opt_.askSignIn && nobody && cfg.flag("options.ask_signin", true);
    return v;
}

void Impl::addAccount(ActionTable& t) {
    t["account.signIn"] = [](Impl& im, const Json& p) {
        im.accounts->signIn(pstr(p, "with", 20));
        return jobj({{"ok", true}});
    };
    t["account.cancel"] = [](Impl& im, const Json&) {
        im.accounts->cancel();
        return jobj({{"ok", true}});
    };
    t["account.signOut"] = [](Impl& im, const Json& p) {
        im.accounts->signOut(pstr(p, "with", 20));
        return jobj({{"ok", true}});
    };
}

}  // namespace vg
