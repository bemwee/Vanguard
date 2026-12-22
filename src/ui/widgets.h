// widgets.h - custom-drawn, animated widgets used by every page.
#pragma once
#include "anim.h"
#include "icons.h"
#include "theme.h"
#include <set>
#include <string>
#include <vector>

namespace vg {

// Text
ImVec2 TextSz(ImFont* f, const char* s);
// top-left anchored
void Txt(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s);
// right edge at p.x
void TxtR(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s);
// centred in rect
void TxtC(ImDrawList* dl, ImFont* f, ImVec2 mn, ImVec2 mx, ImU32 c, const char* s);
std::string Commas(long long v);
// shorten with "..." to fit a width
std::string Fit(ImFont* f, const std::string& s, float maxw);

// Shapes
// soft round glow
void RadialGlow(ImDrawList* dl, ImVec2 centre, float radius, ImU32 col, int segs = 40);
void GlowRect(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float rounding, ImU32 col, float spread, float strength);
void Card(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float hover, float alpha = 1.f, float rounding = 14.f);
void Pill(ImDrawList* dl, ImVec2 mn, ImVec2 mx, ImU32 fill, ImU32 border, float rounding = -1.f);

// Interaction: invisible button over a rect; returns true when clicked
bool Hit(const char* id, ImVec2 mn, ImVec2 mx, bool* hovered = nullptr, bool* held = nullptr);

// Animated widgets (all positions are absolute screen coords)
enum class BtnStyle { Primary, Ghost };
bool Button(ImDrawList* dl, const char* id, ImVec2 mn, ImVec2 mx, const char* label,
            BtnStyle st = BtnStyle::Primary, Icon ic = Icon::None, float alpha = 1.f);
// 44x24
bool Toggle(ImDrawList* dl, const char* id, ImVec2 pos, bool* v, float alpha = 1.f);
// 20x20
bool CheckBox(ImDrawList* dl, const char* id, ImVec2 pos, bool* v, float alpha = 1.f);
void Bar(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float frac, ImU32 colA, ImU32 colB, float alpha = 1.f);
void Sparkline(ImDrawList* dl, ImVec2 mn, ImVec2 mx, const std::vector<float>& d, float scroll, ImU32 col,
               float alpha, float reveal = 1.f);
// pulsing dot
void StatusDot(ImDrawList* dl, ImVec2 c, float r, ImU32 col, float alpha = 1.f);
void Avatar(ImDrawList* dl, ImVec2 c, float r, ImU32 col, const char* letter, float alpha = 1.f);

// stagger helper: 0..1 progress for the i-th element after the page started `t` seconds ago
inline float Stagger(float t, int i, float step = 0.06f, float dur = 0.5f) {
    return EaseOutCubic((t - i * step) / dur);
}

// Debug hooks (used by the headless tests to find things to click and to read what is on screen)
#include <unordered_map>

/// id -> centre of a widget on screen. Registering the same id twice in one frame is a programming mistake
/// (two widgets would answer to one name); `dups` collects them so the UI tests can fail on it.
struct PointMap : std::unordered_map<std::string, ImVec2> {
    std::vector<std::string> dups;
    // controls that stick out of their card on the right
    std::set<std::string> cut;

    ImVec2& operator[](const std::string& k) {
        std::unordered_map<std::string, ImVec2>::iterator it = find(k);
        if (it != end()) {
            dups.push_back(k);
            return it->second;
        }
        return std::unordered_map<std::string, ImVec2>::operator[](k);
    }
};

// id of every button / toggle / input -> its centre on screen (this frame)
PointMap& DebugPoints();
// while on, every string drawn is remembered
void CaptureText(bool on);
// cleared by ClearSeen() at the start of each frame
std::vector<std::string>& SeenText();
void ClearSeen();
bool TextSeen(const std::string& part);
// for text drawn without Txt()
void NoteSeen(const std::string& s);

// Toasts
void Toast(const std::string& msg, bool good = true);
void DrawToasts(ImVec2 display);

}  // namespace vg
