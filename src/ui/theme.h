// theme.h - the crimson look.
#pragma once
#include "imgui.h"

namespace vg {

namespace col {
inline ImU32 bg        = IM_COL32(11, 6, 8, 255);
inline ImU32 sidebar   = IM_COL32(15, 8, 10, 255);
inline ImU32 card      = IM_COL32(21, 12, 15, 255);
inline ImU32 cardHi    = IM_COL32(30, 16, 20, 255);
inline ImU32 border    = IM_COL32(58, 28, 34, 255);
inline ImU32 borderHi  = IM_COL32(150, 52, 66, 255);
inline ImU32 accent    = IM_COL32(232, 57, 77, 255);
inline ImU32 accentHi  = IM_COL32(255, 112, 128, 255);
inline ImU32 accentDim = IM_COL32(110, 30, 42, 255);
inline ImU32 text      = IM_COL32(244, 236, 238, 255);
inline ImU32 textDim   = IM_COL32(168, 150, 156, 255);
inline ImU32 textMute  = IM_COL32(112, 94, 100, 255);
inline ImU32 good      = IM_COL32(76, 207, 138, 255);
inline ImU32 warn      = IM_COL32(240, 185, 70, 255);
inline ImU32 info      = IM_COL32(94, 162, 255, 255);
}  // namespace col

struct ThemeDef { const char* key; const char* name; ImU32 accent, accentHi, accentDim, borderHi, border, bg, sidebar, card, cardHi; };
const ThemeDef* Themes(int* count);                // the colour themes on the Customize page
bool ApplyTheme(const char* key);                  // sets the colours (call between frames) and rebuilds the ImGui style; false for an unknown key

struct Fonts {
    ImFont* body = nullptr;   // 16
    ImFont* small = nullptr;  // 13
    ImFont* mid = nullptr;    // 19
    ImFont* title = nullptr;  // 32
    ImFont* big = nullptr;    // 42
};
extern Fonts F;

void LoadFonts(float scale = 1.f);   // call before the first frame (and the backend's font build)
void ApplyStyle();                   // global ImGui style + colours

}  // namespace vg
