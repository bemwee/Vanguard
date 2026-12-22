// theme.h - colours, corner shapes and fonts.
#pragma once
#include "imgui.h"

namespace vg {

namespace col {
inline ImU32 bg = IM_COL32(11, 6, 8, 255);
inline ImU32 sidebar = IM_COL32(15, 8, 10, 255);
inline ImU32 card = IM_COL32(21, 12, 15, 255);
inline ImU32 cardHi = IM_COL32(30, 16, 20, 255);
inline ImU32 border = IM_COL32(58, 28, 34, 255);
inline ImU32 borderHi = IM_COL32(150, 52, 66, 255);
inline ImU32 accent = IM_COL32(232, 57, 77, 255);
inline ImU32 accentHi = IM_COL32(255, 112, 128, 255);
inline ImU32 accentDim = IM_COL32(110, 30, 42, 255);
inline ImU32 text = IM_COL32(244, 236, 238, 255);
inline ImU32 textDim = IM_COL32(168, 150, 156, 255);
inline ImU32 textMute = IM_COL32(112, 94, 100, 255);
inline ImU32 good = IM_COL32(76, 207, 138, 255);
inline ImU32 warn = IM_COL32(240, 185, 70, 255);
inline ImU32 info = IM_COL32(94, 162, 255, 255);
}  // namespace col

struct ThemeDef {
    const char* key;
    const char* name;
    ImU32 accent, accentHi, accentDim, borderHi, border, bg, sidebar, card, cardHi;
};

// the colour themes on the Customize page
const ThemeDef* Themes(int* count);
// sets the colours (call between frames) and rebuilds the ImGui style; false for an unknown key
bool ApplyTheme(const char* key);

struct ShapeDef {
    const char* key;
    const char* name;
    // how much rounder than the classic look; 0 = square
    float round;
};

// the corner shapes on the Customize page
const ShapeDef* Shapes(int* count);
bool ApplyShape(const char* key);
/// a corner radius in the chosen shape (r = the classic one)
float Corner(float r);
/// black or white, whichever can be read on this colour
ImU32 TextOn(ImU32 fill);

struct Fonts {
    // 16
    ImFont* body = nullptr;
    // 13
    ImFont* small = nullptr;
    // 19
    ImFont* mid = nullptr;
    // 32
    ImFont* title = nullptr;
    // 42
    ImFont* big = nullptr;
};

extern Fonts F;

// call before the first frame (and the backend's font build)
void LoadFonts(float scale = 1.f);
// global ImGui style + colours
void ApplyStyle();

}  // namespace vg
