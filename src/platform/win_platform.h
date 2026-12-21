// win_platform.h - what only Windows can do: file dialogs, opening links, restarting, protecting secrets with
// DPAPI. This header does not include windows.h (Windows defines macros such as `small` that clash with
// ordinary names).
#pragma once
#include <string>
#include "../app/controller.h"
#include "winstr.h"

namespace vg {
namespace winplat {

/// the full path of the running Vanguard.exe (UTF-8)
std::string exePath();
/// secrets in the settings file are encrypted with the Windows account (DPAPI): only this person on this PC
/// can read them
void installSecretBackend();
/// fills the hooks (openUrl, openPath, pickFile, saveFile, restart) and the exe location
void fillPlatform(Platform& p);
/// the window the file dialogs belong to (null = none yet)
void setDialogOwner(void* hwnd);

// namespace winplat
}  // namespace winplat

// namespace vg
}  // namespace vg
