// widgets.h - custom-drawn, animated widgets used by every page.
#pragma once
#include "anim.h"
#include "icons.h"
#include "theme.h"
#include <string>
#include <vector>

namespace vg {

// ---------- text
ImVec2 TextSz(ImFont* f, const char* s);
void Txt(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s);                  // top-left anchored
void TxtR(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s);                 // right edge at p.x
void TxtC(ImDrawList* dl, ImFont* f, ImVec2 mn, ImVec2 mx, ImU32 c, const char* s);     // centred in rect
std::string Commas(long long v);
std::string Fit(ImFont* f, const std::string& s, float maxw);   // shorten with "..." to fit a width

// ---------- shapes
void RadialGlow(ImDrawList* dl, ImVec2 centre, float radius, ImU32 col, int segs = 40);   // soft round glow
void GlowRect(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float rounding, ImU32 col, float spread, float strength);
void Card(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float hover, float alpha = 1.f, float rounding = 14.f);
void Pill(ImDrawList* dl, ImVec2 mn, ImVec2 mx, ImU32 fill, ImU32 border, float rounding = -1.f);

// ---------- interaction: invisible button over a rect; returns true when clicked
bool Hit(const char* id, ImVec2 mn, ImVec2 mx, bool* hovered = nullptr, bool* held = nullptr);

// ---------- animated widgets (all positions are absolute screen coords)
enum class BtnStyle { Primary, Ghost };
bool Button(ImDrawList* dl, const char* id, ImVec2 mn, ImVec2 mx, const char* label, BtnStyle st = BtnStyle::Primary, Icon ic = Icon::None, float alpha = 1.f);
bool Toggle(ImDrawList* dl, const char* id, ImVec2 pos, bool* v, float alpha = 1.f);   // 44x24
bool CheckBox(ImDrawList* dl, const char* id, ImVec2 pos, bool* v, float alpha = 1.f); // 20x20
void Bar(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float frac, ImU32 colA, ImU32 colB, float alpha = 1.f);
void Sparkline(ImDrawList* dl, ImVec2 mn, ImVec2 mx, const std::vector<float>& d, float scroll, ImU32 col, float alpha, float reveal = 1.f);
void StatusDot(ImDrawList* dl, ImVec2 c, float r, ImU32 col, float alpha = 1.f);       // pulsing dot
void Avatar(ImDrawList* dl, ImVec2 c, float r, ImU32 col, const char* letter, float alpha = 1.f);

// stagger helper: 0..1 progress for the i-th element after the page started `t` seconds ago
inline float Stagger(float t, int i, float step = 0.06f, float dur = 0.5f) { return EaseOutCubic((t - i * step) / dur); }

// ---------- debug hooks (used by the headless tests to find things to click and to read what is on screen)
#include <unordered_map>
/// id -> centre of a widget on screen. Registering the same id twice in one frame is a programming mistake (two widgets
/// would answer to one name); `dups` collects them so the UI tests can fail on it.
struct PointMap : std::unordered_map<std::string, ImVec2> {
    std::vector<std::string> dups;
    ImVec2& operator[](const std::string& k) {
        std::unordered_map<std::string, ImVec2>::iterator it = find(k);
        if (it != end()) { dups.push_back(k); return it->second; }
        return std::unordered_map<std::string, ImVec2>::operator[](k);
    }
};
PointMap& DebugPoints();                 // id of every button / toggle / input -> its centre on screen (this frame)
void CaptureText(bool on);                                              // while on, every string drawn is remembered
std::vector<std::string>& SeenText();                                   // cleared by ClearSeen() at the start of each frame
void ClearSeen();
bool TextSeen(const std::string& part);
void NoteSeen(const std::string& s);                                    // for text drawn without Txt()

// ---------- toasts
void Toast(const std::string& msg, bool good = true);
void DrawToasts(ImVec2 display);

}  // namespace vg
