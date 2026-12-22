// logo.h - the Vanguard V. The same shape is drawn in the sidebar, on the window's own icon (in the colours
// of the chosen theme) and in assets/vanguard.ico (made by tools/icon.cpp).
#pragma once
#include <vector>
#include "imgui.h"

namespace vg {

/// a square picture, 4 bytes (red, green, blue, alpha) per pixel, top row first
std::vector<unsigned char> LogoPixels(int size, ImU32 light, ImU32 accent, ImU32 dark);

/// on the screen; c is the centre
void DrawLogo(ImDrawList* dl, ImVec2 c, float size);

}  // namespace vg
