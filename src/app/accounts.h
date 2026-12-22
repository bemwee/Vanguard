// accounts.h - "Continue with Discord / Google": shows who is using Vanguard. The login happens in the
// person's own browser; Vanguard only ever gets a name and a picture, and gives the login back right after.
#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "../core/net.h"
#include "../core/oauth.h"

namespace vg {

/// Vanguard's own registration at Discord and Google. An empty id switches that button off.
struct SignInIds {
    std::string discord, google, googleSecret;
    // the address http://127.0.0.1:<port>/callback must be a Redirect of the Discord application
    int port = 47821;
};

// the ones this program was built with
SignInIds builtInIds();

class Accounts {
public:
    Accounts(Net* net, const std::string& home, const SignInIds& ids);
    ~Accounts();

    // in the web browser
    std::function<bool(const std::string& url)> openUrl;
    // something the window shows has changed
    std::function<void()> changed;

    /// {"discord": {id, name, handle, picture} or null, "google": ..., "waiting": "discord", "error": "",
    /// "can": {"discord": true, "google": false}}
    Json state();
    bool signedIn();

    // opens the browser and returns; state() tells how it goes. Throws UserError when it can't start.
    void signIn(const std::string& who);
    void cancel();
    void signOut(const std::string& who);
    // when the program closes
    void stop();

    double waitSeconds = 300;

private:
    struct Attempt {
        std::string who, verifier, redirect;
    };

    void load();
    void save();
    Json person(const Attempt& a, const std::string& code);
    HttpResponse ask(const std::string& method, const std::string& url, const std::string& bearer,
                     const std::string& form = "");
    void finish(const std::string& error);

    Net* net_;
    std::string home_;
    SignInIds ids_;
    std::mutex mu_;
    std::condition_variable cv_;
    Json who_ = Json::object();
    std::string waiting_, error_;
    bool over_ = true;
    // answers from the browser that are being handled right now
    std::atomic<int> busy_{0};
    // one login at a time
    std::mutex startMu_;
    std::unique_ptr<CallbackServer> server_;
    std::thread watch_;
};

}  // namespace vg
