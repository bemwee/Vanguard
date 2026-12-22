// account.h - who is using Vanguard: the name and picture at the top right, and the sign-in window.
#pragma once
#include <functional>
#include "app.h"

namespace vg {

/// makes a picture the graphics card can draw (filled in by the Windows window). Without it, and in the
/// tests, a letter is shown instead of the picture.
extern std::function<ImTextureID(const unsigned char* pixels, int size)> MakeTexture;
// the graphics device was lost: load the pictures again
void ForgetPictures();

/// drawn at the right end of the page's first line
void DrawAccount(App& a, float contentWidth);
/// first = shown by itself when the program starts
void OpenAccount(App& a, bool first);

}  // namespace vg
