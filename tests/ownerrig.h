// ownerrig.h - helpers shared by the owner / updater / license tests
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "fake_github.h"
#include "testutil.h"
#include "../src/core/config.h"
#include "../src/core/crypto.h"
#include "../src/core/license.h"
#include "../src/core/licensestate.h"
#include "../src/core/ownerkit.h"
#include "../src/core/remote.h"
#include "../src/core/updater.h"
#include "../src/core/version.h"

namespace orig {
using namespace vg;

// a throw-away key pair made only for the tests (the real private key is never used here)
static const char* const kSeed = "1f1e1d1c1b1a191817161514131211100f0e0d0c0b0a09080706050403020100";
static const char* const kPub = "712651f450ba05b63898b99ef5f7ba45632e8e2527f7f715cd671ec4024cc51e";
static const char* const kOtherSeed = "4242424242424242424242424242424242424242424242424242424242424242";

/// the text "VG-VER-MARK<x.y.z>" built at run time, so this test program never carries a second marker of its
/// own
inline std::string mark(const std::string& v) {
    static const char pre[] = {'V', 'G', '-', 'V', 'E', 'R', '-', 'M', 'A', 'R', 'K', '<'};
    return std::string(pre, sizeof pre) + v + ">";
}

/// something that looks enough like a Windows program for the owner kit: "MZ", filler, the version marker,
/// more filler
inline std::string fakeExe(const std::string& version, size_t size = 130000, char fill = 'a') {
    std::string s = "MZ";
    s += std::string(40000, '\x90');
    s += mark(version);
    while (s.size() < size) {
        s += (char)(fill + (int)(s.size() % 23));
    }
    return s;
}

inline std::string seedBytes(const std::string& hex) {
    std::string b;
    hexDecode(hex, b);
    return b;
}

inline std::string signExe(const std::string& exe, const std::string& seedHex = kSeed) {
    return ed25519Sign(exe, seedBytes(seedHex));
}

template <class F>
std::string errOf(F f) {
    try {
        f();
    } catch (const UserError& e) {
        return e.what();
    }
    return "<no error>";
}

inline owner::OwnerConfig cfgFor(const fake::GitHub& g, const std::string& seed = kSeed) {
    owner::OwnerConfig c;
    c.privateKey = seed;
    c.githubToken = g.token;
    c.repo = g.repo;
    return c;
}

struct KitRig {
    fake::GitHub gh;
    TempDir td;
    owner::Kit kit;

    KitRig() : kit(&gh, cfgFor(gh)) {
        kit.publicKeyHex = kPub;
        kit.issuedLog = td.file("issued_keys.txt");
    }

    std::string writeExe(const std::string& bytes, const std::string& name = "Vanguard.exe") {
        std::string p = td.file(name);
        writeFile(p, bytes);
        return p;
    }
};

struct LicRig {
    TempDir td;
    Config cfg;
    LicenseState st;

    explicit LicRig(const std::string& machine = "VM-AAAAAAAAAAAA")
        : cfg(td.file("config.json")),
          st(&cfg, td.file("data"), machine, td.file("legacy/activations.json")) {
        st.publicKeyHex = kPub;
    }
};

// namespace orig
}  // namespace orig
