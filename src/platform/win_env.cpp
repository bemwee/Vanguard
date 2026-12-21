// win_env.cpp - environment variables as UTF-8. The plain C library hands back text in the PC's language code
// page, which turns a user name like "José" into bytes the rest of Vanguard (UTF-8 everywhere) would misread
// - and the settings folder lives under that name.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <string>
#include <vector>
#include "winstr.h"
#include <windows.h>

namespace vg {

std::string envVarWin(const char* name) {
    if (!name)
        return std::string();
    std::wstring wname = winplat::toWide(name);
    DWORD need = GetEnvironmentVariableW(wname.c_str(), nullptr, 0);
    if (need == 0)
        return std::string();
    std::vector<wchar_t> buf((size_t)need + 1, L'\0');
    DWORD got = GetEnvironmentVariableW(wname.c_str(), buf.data(), (DWORD)buf.size());
    if (got == 0 || got >= buf.size())
        return std::string();
    return winplat::toUtf8(std::wstring(buf.data(), got));
}

// namespace vg
}  // namespace vg

// _WIN32
#endif
