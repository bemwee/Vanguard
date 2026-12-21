// winstr.h - UTF-8 <-> UTF-16 for the Windows layer (Vanguard keeps all its text as UTF-8; Windows wants
// UTF-16).
#pragma once
#include <string>

namespace vg {
namespace winplat {
std::string toUtf8(const std::wstring& w);
std::wstring toWide(const std::string& s);
// namespace winplat
}  // namespace winplat

// namespace vg
}  // namespace vg
