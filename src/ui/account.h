// account.h - who is using Vanguard: the name and picture at the top right, and the sign-in window.
#pragma once
#include "app.h"

namespace vg {

/// drawn at the right end of the page's first line
void DrawAccount(App& a, float contentWidth);
/// first = shown by itself when the program starts
void OpenAccount(App& a, bool first);

}  // namespace vg
