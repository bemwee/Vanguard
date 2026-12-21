// anim.h - tiny animation toolkit: easing, smoothing, colour helpers.
#pragma once
#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <unordered_map>

namespace vg {

inline float Clamp01(float x) {
    return x < 0.f ? 0.f : (x > 1.f ? 1.f : x);
}

inline float Lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

inline float EaseOutCubic(float t) {
    t = Clamp01(t);
    float u = 1.f - t;
    return 1.f - u * u * u;
}

inline float EaseInOutCubic(float t) {
    t = Clamp01(t);
    return t < .5f ? 4.f * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 3.f) / 2.f;
}

inline float EaseOutBack(float t) {
    t = Clamp01(t);
    const float c1 = 1.70158f, c3 = c1 + 1.f;
    float u = t - 1.f;
    return 1.f + c3 * u * u * u + c1 * u * u;
}

// Frame-rate independent "move towards target" (exponential smoothing).
inline float Approach(float cur, float target, float rate, float dt) {
    return cur + (target - cur) * (1.f - std::exp(-rate * dt));
}

// Named animated floats keyed by ImGui ids, so any widget can have smooth hover/press/value state.
struct AnimStore {
    std::unordered_map<ImGuiID, float> v;

    float& At(ImGuiID id, float init) {
        auto it = v.find(id);
        if (it == v.end())
            it = v.emplace(id, init).first;
        return it->second;
    }

    float Smooth(ImGuiID id, float target, float rate = 14.f, float init = 0.f) {
        float& x = At(id, init);
        x = Approach(x, target, rate, ImGui::GetIO().DeltaTime);
        if (std::fabs(x - target) < 0.0005f)
            x = target;
        return x;
    }
};

AnimStore& Anim();

// Colour helpers (all colours are ImU32 = ABGR packed by IM_COL32)
inline ImU32 Mix(ImU32 a, ImU32 b, float t) {
    t = Clamp01(t);
    auto ch = [&](int sh) {
        return (ImU32)(((a >> sh) & 255) * (1.f - t) + ((b >> sh) & 255) * t + .5f);
    };
    return (ch(IM_COL32_R_SHIFT) << IM_COL32_R_SHIFT) | (ch(IM_COL32_G_SHIFT) << IM_COL32_G_SHIFT) |
           (ch(IM_COL32_B_SHIFT) << IM_COL32_B_SHIFT) | (ch(IM_COL32_A_SHIFT) << IM_COL32_A_SHIFT);
}

// Multiply alpha by `a` AND by the current ImGui style alpha (so page fades also fade custom drawing).
inline ImU32 Fade(ImU32 c, float a = 1.f) {
    float al = ((c >> IM_COL32_A_SHIFT) & 255) * Clamp01(a) * ImGui::GetStyle().Alpha;
    return (c & ~IM_COL32_A_MASK) | ((ImU32)(al + .5f) << IM_COL32_A_SHIFT);
}

// namespace vg
}  // namespace vg
