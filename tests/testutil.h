// testutil.h - small helpers shared by the tests
#pragma once
#include <filesystem>
#include "../src/core/discord.h"
#include "../src/core/util.h"
#include "fake_discord.h"

inline std::string slashes(std::string p) {
    for (char& c : p)
        if (c == '\\')
            c = '/';
    return p;
    // Windows writes paths with a backslash
}

struct TempDir {
    std::string path;

    TempDir() {
        path = std::filesystem::weakly_canonical(std::filesystem::temp_directory_path()).generic_string();
        if (path.empty() || path.back() != '/')
            path += "/";
        path += "vgtest_" + vg::randomHex(6);
        vg::makeDirs(path);
    }

    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }

    std::string file(const std::string& n) const { return vg::pathJoin(path, n); }
};

/// an Api that never really sleeps; `slept` adds up the time it would have waited
struct TestApi {
    fake::Discord* d;
    vg::Api api;
    double slept = 0;

    explicit TestApi(fake::Discord& fd) : d(&fd), api(&fd, fd.botToken) {
        api.sleeper = [this](double s) {
            slept += s;
        };
    }
};
