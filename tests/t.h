// t.h - a tiny test framework: TEST(name){ ... CHECK(x); CHECK_EQ(a,b); }
#pragma once
#include <cstdio>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace tt {
struct Case {
    const char* name;
    std::function<void()> fn;
};

inline std::vector<Case>& cases() {
    static std::vector<Case> c;
    return c;
}

inline int& failures() {
    static int f = 0;
    return f;
}

inline const char*& current() {
    static const char* c = "";
    return c;
}

struct Reg {
    Reg(const char* n, std::function<void()> f) { cases().push_back({n, std::move(f)}); }
};

template <class A, class B>
inline bool eq(const A& a, const B& b) {
    return a == b;
}

inline bool eq(const char* a, const std::string& b) {
    return b == a;
}

inline bool eq(const std::string& a, const char* b) {
    return a == b;
}

inline bool eq(const char* a, const char* b) {
    return std::string(a) == std::string(b);
}

template <class T>
inline std::string show(const T& v) {
    std::ostringstream o;
    o << v;
    return o.str();
}

inline std::string show(const std::string& v) {
    return "\"" + v + "\"";
}

inline std::string show(bool v) {
    return v ? "true" : "false";
}

inline int runAll(int argc, char** argv) {
    std::string only = argc > 1 ? argv[1] : "";
    // a second argument "2/4" runs only the second quarter, so several can run side by side
    int ran = 0, part = 0, parts = 1, at = 0;
    if (argc > 2)
        std::sscanf(argv[2], "%d/%d", &part, &parts);
    for (auto& c : cases()) {
        if (!only.empty() && std::string(c.name).find(only) == std::string::npos)
            continue;
        if (parts > 1 && at++ % parts != part - 1)
            continue;
        int before = failures();
        current() = c.name;
        try {
            c.fn();
        } catch (const std::exception& e) {
            std::printf("  FAIL (exception) in %s: %s\n", c.name, e.what());
            failures()++;
        } catch (...) {
            std::printf("  FAIL (unknown exception) in %s\n", c.name);
            failures()++;
        }
        std::printf("%s %s\n", failures() == before ? "ok  " : "FAIL", c.name);
        std::fflush(stdout);
        ran++;
    }
    std::printf("\n%d tests, %d failed checks\n", ran, failures());
    return failures() ? 1 : 0;
}

// namespace tt
}  // namespace tt

#define TEST(name)                                 \
    static void test_##name();                     \
    static tt::Reg reg_##name(#name, test_##name); \
    static void test_##name()
#define CHECK(x)                                                               \
    do {                                                                       \
        if (!(x)) {                                                            \
            std::printf("  CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #x); \
            tt::failures()++;                                                  \
        }                                                                      \
    } while (0)
#define CHECK_EQ(a, b)                                                                                       \
    do {                                                                                                     \
        auto&& _a = (a);                                                                                     \
        auto&& _b = (b);                                                                                     \
        if (!tt::eq(_a, _b)) {                                                                               \
            std::printf("  CHECK_EQ failed %s:%d: %s == %s\n    got:      %s\n    expected: %s\n", __FILE__, \
                        __LINE__, #a, #b, tt::show(_a).c_str(), tt::show(_b).c_str());                       \
            tt::failures()++;                                                                                \
        }                                                                                                    \
    } while (0)
