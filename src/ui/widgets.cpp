#include "widgets.h"
#include "imgui_internal.h"
#include <cstdio>
#include <cstring>
#include <cstdint>

namespace vg {

PointMap& DebugPoints() {
    static PointMap m;
    return m;
}

static bool g_capture = false;

void CaptureText(bool on) {
    g_capture = on;
}

std::vector<std::string>& SeenText() {
    static std::vector<std::string> v;
    return v;
}

void ClearSeen() {
    SeenText().clear();
    DebugPoints().clear();
    DebugPoints().dups.clear();
    DebugPoints().cut.clear();
}

void NoteSeen(const std::string& s) {
    if (g_capture)
        SeenText().push_back(s);
}

bool TextSeen(const std::string& part) {
    for (const auto& s : SeenText()) {
        if (s.find(part) != std::string::npos)
            return true;
    }
    return false;
}

// Text
// Text that comes from Discord or the log can hold things the font has no picture for (emoji, rare symbols) -
// they would show as "?". Leave those out instead (plain ASCII, the common case, is passed through
// untouched).
static bool Plain(const char* s) {
    for (; *s; ++s)
        if ((unsigned char)*s >= 0x80)
            return false;
    return true;
}

static std::string Clean(ImFont* f, const char* s) {
    std::string out;
    bool dropped = false;
    for (const char* p = s; *p;) {
        unsigned int c = 0;
        int n = ImTextCharFromUtf8(&c, p, nullptr);
        if (n <= 0)
            break;
        bool ok = c < 0x80 || (c <= 0xFFFFu && f->FindGlyphNoFallback((ImWchar)c) != nullptr);
        if (ok)
            out.append(p, (size_t)n);
        else
            dropped = true;
        p += n;
    }
    // "<emoji> Name" -> "Name"
    if (dropped) {
        size_t i = 0;
        while (i < out.size() && out[i] == ' ')
            i++;
        out.erase(0, i);
    }
    return out;
}

ImVec2 TextSz(ImFont* f, const char* s) {
    if (Plain(s))
        return f->CalcTextSizeA(f->FontSize, 100000.f, 0.f, s);
    std::string t = Clean(f, s);
    return f->CalcTextSizeA(f->FontSize, 100000.f, 0.f, t.c_str());
}

void Txt(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s) {
    if (Plain(s)) {
        if (g_capture)
            SeenText().push_back(s);
        dl->AddText(f, f->FontSize, p, c, s);
        return;
    }
    std::string t = Clean(f, s);
    if (g_capture)
        SeenText().push_back(t);
    dl->AddText(f, f->FontSize, p, c, t.c_str());
}

void TxtR(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 c, const char* s) {
    p.x -= TextSz(f, s).x;
    Txt(dl, f, p, c, s);
}

void TxtC(ImDrawList* dl, ImFont* f, ImVec2 mn, ImVec2 mx, ImU32 c, const char* s) {
    ImVec2 sz = TextSz(f, s);
    Txt(dl, f, ImVec2(std::floor((mn.x + mx.x - sz.x) * .5f), std::floor((mn.y + mx.y - sz.y) * .5f)), c, s);
}

std::string Commas(long long v) {
    std::string s = std::to_string(v < 0 ? -v : v), out;
    int n = (int)s.size();
    for (int i = 0; i < n; i++) {
        out += s[i];
        int left = n - 1 - i;
        if (left > 0 && left % 3 == 0)
            out += ',';
    }
    return v < 0 ? "-" + out : out;
}

std::string Fit(ImFont* f, const std::string& s, float maxw) {
    if (TextSz(f, s.c_str()).x <= maxw)
        return s;
    std::string t = s;
    while (t.size() > 1) {
        t.pop_back();
        // keep UTF-8 intact
        while (t.size() > 1 && (t.back() & 0xC0) == 0x80)
            t.pop_back();
        if (TextSz(f, (t + "...").c_str()).x <= maxw)
            break;
    }
    return t + "...";
}

// Shapes
void RadialGlow(ImDrawList* dl, ImVec2 c, float r, ImU32 col, int segs) {
    const int R = 5;
    const float a0 = (float)((col >> IM_COL32_A_SHIFT) & 255);
    if (a0 < 1.f || r < 1.f)
        return;
    ImVec2 uv = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    const int nTri = segs + (R - 1) * 2 * segs;
    dl->PrimReserve(nTri * 3, 1 + R * segs);
    const ImDrawIdx base = (ImDrawIdx)dl->_VtxCurrentIdx;
    auto colAt = [&](int ring) {
        float t = (float)ring / R, k = (1.f - t);
        k = k * k;
        return (col & ~IM_COL32_A_MASK) | ((ImU32)(a0 * k + .5f) << IM_COL32_A_SHIFT);
    };
    dl->PrimWriteVtx(c, uv, colAt(0));
    for (int ring = 1; ring <= R; ring++) {
        float rr = r * ring / R;
        for (int i = 0; i < segs; i++) {
            float a = 6.2831853f * i / segs;
            dl->PrimWriteVtx(ImVec2(c.x + std::cos(a) * rr, c.y + std::sin(a) * rr), uv, colAt(ring));
        }
    }
    for (int i = 0; i < segs; i++) {
        dl->PrimWriteIdx(base);
        dl->PrimWriteIdx((ImDrawIdx)(base + 1 + i));
        dl->PrimWriteIdx((ImDrawIdx)(base + 1 + (i + 1) % segs));
    }
    for (int ring = 1; ring < R; ring++) {
        int o0 = 1 + (ring - 1) * segs, o1 = 1 + ring * segs;
        for (int i = 0; i < segs; i++) {
            int j = (i + 1) % segs;
            dl->PrimWriteIdx((ImDrawIdx)(base + o0 + i));
            dl->PrimWriteIdx((ImDrawIdx)(base + o1 + i));
            dl->PrimWriteIdx((ImDrawIdx)(base + o1 + j));
            dl->PrimWriteIdx((ImDrawIdx)(base + o0 + i));
            dl->PrimWriteIdx((ImDrawIdx)(base + o1 + j));
            dl->PrimWriteIdx((ImDrawIdx)(base + o0 + j));
        }
    }
}

void GlowRect(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float rounding, ImU32 col, float spread, float strength) {
    const int N = 6;
    rounding = Corner(rounding);
    for (int i = N; i >= 1; i--) {
        float t = (float)i / N, e = spread * t;
        float a = strength * (1.f - t) * (1.f - t) * 0.9f + strength * 0.04f;
        dl->AddRectFilled(ImVec2(mn.x - e, mn.y - e), ImVec2(mx.x + e, mx.y + e), Fade(col, a * 0.5f),
                          rounding + e);
    }
}

void Card(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float hover, float alpha, float rounding) {
    if (hover > 0.01f)
        GlowRect(dl, mn, mx, rounding, col::accent, 18.f, 0.16f * hover * alpha);
    rounding = Corner(rounding);
    dl->AddRectFilled(mn, mx, Fade(Mix(col::card, col::cardHi, hover), alpha), rounding);
    dl->AddRect(mn, mx, Fade(Mix(col::border, col::borderHi, hover * 0.85f), alpha), rounding, 0, 1.f);
}

void Pill(ImDrawList* dl, ImVec2 mn, ImVec2 mx, ImU32 fill, ImU32 border, float rounding) {
    if (rounding < 0)
        rounding = (mx.y - mn.y) * .5f;
    rounding = Corner(rounding);
    dl->AddRectFilled(mn, mx, fill, rounding);
    if (border)
        dl->AddRect(mn, mx, border, rounding, 0, 1.f);
}

// Interaction
bool Hit(const char* id, ImVec2 mn, ImVec2 mx, bool* hovered, bool* held) {
    ImGui::SetCursorScreenPos(mn);
    bool clicked = ImGui::InvisibleButton(id, ImVec2(std::max(1.f, mx.x - mn.x), std::max(1.f, mx.y - mn.y)));
    if (hovered)
        *hovered = ImGui::IsItemHovered();
    if (held)
        *held = ImGui::IsItemActive();
    return clicked;
}

// Ripples (button click feedback)
struct Ripple {
    ImVec2 p;
    double t0 = -100;
};

static std::unordered_map<ImGuiID, Ripple>& Ripples() {
    static std::unordered_map<ImGuiID, Ripple> r;
    return r;
}

bool Button(ImDrawList* dl, const char* id, ImVec2 mn, ImVec2 mx, const char* label, BtnStyle st, Icon ic,
            float alpha) {
    DebugPoints()[id] = ImVec2((mn.x + mx.x) * .5f, (mn.y + mx.y) * .5f);
    ImGui::PushID(id);
    bool hov = false, held = false;
    bool clicked = Hit("##b", mn, mx, &hov, &held);
    ImGuiID gid = ImGui::GetItemID();
    ImGui::PopID();
    float h = Anim().Smooth(gid, hov ? 1.f : 0.f, 14.f);
    float p = Anim().Smooth(gid + 1, held ? 1.f : 0.f, 30.f);
    double now = ImGui::GetTime();
    if (clicked) {
        Ripple& r = Ripples()[gid];
        r.p = ImGui::GetIO().MousePos;
        r.t0 = now;
    }

    const float rnd = Corner(10.f);
    float inset = p * 1.5f;
    ImVec2 a(mn.x + inset, mn.y + inset), b(mx.x - inset, mx.y - inset);
    ImU32 fill, border, txt;
    if (st == BtnStyle::Primary) {
        if (h > 0.01f)
            GlowRect(dl, a, b, 10.f, col::accent, 16.f, 0.5f * h * alpha);
        fill = Fade(Mix(col::accent, col::accentHi, h * 0.45f), alpha);
        border = 0;
        txt = Fade(TextOn(col::accent), alpha);
    } else {
        fill = Fade(Mix(col::card, col::accentDim, h * 0.7f), alpha);
        border = Fade(Mix(col::border, col::accent, h), alpha);
        txt = Fade(Mix(col::textDim, col::text, h), alpha);
    }
    dl->AddRectFilled(a, b, fill, rnd);
    if (border)
        dl->AddRect(a, b, border, rnd, 0, 1.f);
    // ripple
    auto it = Ripples().find(gid);
    if (it != Ripples().end()) {
        float t = (float)((now - it->second.t0) / 0.6);
        if (t >= 0.f && t < 1.f) {
            dl->PushClipRect(a, b, true);
            float rad = EaseOutCubic(t) * std::max(b.x - a.x, b.y - a.y) * 1.1f;
            dl->AddCircleFilled(it->second.p, rad, Fade(IM_COL32(255, 255, 255, 60), (1.f - t) * alpha), 40);
            dl->PopClipRect();
        }
    }
    // label (+ icon)
    ImVec2 ts = TextSz(F.body, label);
    float iw = ic != Icon::None ? 18.f + 8.f : 0.f;
    float x = (a.x + b.x - ts.x - iw) * .5f, cy = (a.y + b.y) * .5f;
    if (ic != Icon::None) {
        DrawIcon(dl, ic, ImVec2(x + 9.f, cy), 16.f, txt, 1.7f);
        x += iw;
    }
    Txt(dl, F.body, ImVec2(std::floor(x), std::floor(cy - ts.y * .5f)), txt, label);
    return clicked;
}

bool Toggle(ImDrawList* dl, const char* id, ImVec2 pos, bool* v, float alpha) {
    ImVec2 mn = pos, mx(pos.x + 44.f, pos.y + 24.f);
    DebugPoints()[id] = ImVec2(pos.x + 22.f, pos.y + 12.f);
    ImGui::PushID(id);
    bool hov = false;
    bool clicked = Hit("##t", mn, mx, &hov);
    ImGuiID gid = ImGui::GetItemID();
    ImGui::PopID();
    if (clicked)
        *v = !*v;
    float k = Anim().Smooth(gid, *v ? 1.f : 0.f, 16.f, *v ? 1.f : 0.f);
    float h = Anim().Smooth(gid + 1, hov ? 1.f : 0.f, 14.f);
    if (k > 0.01f)
        GlowRect(dl, mn, mx, 12.f, col::accent, 10.f, 0.35f * k * alpha);
    dl->AddRectFilled(mn, mx, Fade(Mix(Mix(col::cardHi, col::border, h), col::accent, k), alpha),
                      Corner(12.f));
    float kx = Lerp(pos.x + 12.f, pos.x + 32.f, k);
    ImU32 knob = Fade(Mix(col::textDim, TextOn(col::accent), k), alpha);
    float kr = 8.f + h * 0.6f;
    if (Corner(1.f) > 0.f)
        dl->AddCircleFilled(ImVec2(kx, pos.y + 12.f), kr, knob, 20);
    else
        dl->AddRectFilled(ImVec2(kx - kr, pos.y + 12.f - kr), ImVec2(kx + kr, pos.y + 12.f + kr), knob);
    return clicked;
}

bool CheckBox(ImDrawList* dl, const char* id, ImVec2 pos, bool* v, float alpha) {
    ImVec2 mn = pos, mx(pos.x + 20.f, pos.y + 20.f);
    ImGui::PushID(id);
    bool hov = false;
    bool clicked = Hit("##c", mn, mx, &hov);
    ImGuiID gid = ImGui::GetItemID();
    ImGui::PopID();
    if (clicked)
        *v = !*v;
    float k = Anim().Smooth(gid, *v ? 1.f : 0.f, 18.f, *v ? 1.f : 0.f);
    float h = Anim().Smooth(gid + 1, hov ? 1.f : 0.f, 14.f);
    dl->AddRectFilled(mn, mx, Fade(Mix(col::card, col::accent, k), alpha), Corner(6.f));
    dl->AddRect(mn, mx, Fade(Mix(Mix(col::border, col::borderHi, h), col::accent, k), alpha), Corner(6.f), 0,
                1.4f);
    if (k > 0.001f) {
        // draw the tick progressively
        ImVec2 A(pos.x + 5.2f, pos.y + 10.4f), B(pos.x + 8.6f, pos.y + 14.0f), C(pos.x + 15.2f, pos.y + 6.2f);
        float l1 = std::hypot(B.x - A.x, B.y - A.y), l2 = std::hypot(C.x - B.x, C.y - B.y);
        float len = (l1 + l2) * Clamp01(k * 1.15f);
        dl->PathLineTo(A);
        if (len <= l1)
            dl->PathLineTo(ImVec2(Lerp(A.x, B.x, len / l1), Lerp(A.y, B.y, len / l1)));
        else {
            dl->PathLineTo(B);
            float t = (len - l1) / l2;
            dl->PathLineTo(ImVec2(Lerp(B.x, C.x, t), Lerp(B.y, C.y, t)));
        }
        dl->PathStroke(Fade(TextOn(col::accent), alpha * Clamp01(k * 3.f)), 0, 2.2f);
    }
    return clicked;
}

void Bar(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float frac, ImU32 colA, ImU32 colB, float alpha) {
    float h = mx.y - mn.y, r = Corner(h * .5f);
    dl->AddRectFilled(mn, mx, Fade(col::cardHi, alpha), r);
    frac = Clamp01(frac);
    float w = std::max(h, (mx.x - mn.x) * frac);
    if (frac <= 0.001f)
        return;
    ImVec2 fb(mn.x + w, mx.y);
    GlowRect(dl, mn, fb, h * .5f, colA, 8.f, 0.28f * alpha);
    dl->AddRectFilled(mn, fb, Fade(Mix(colA, colB, frac), alpha), r);
    // shimmer sweep
    float ph = std::fmod((float)ImGui::GetTime() * 0.45f, 1.6f) - 0.3f;
    float sx = mn.x + (fb.x - mn.x) * ph;
    dl->PushClipRect(mn, fb, true);
    dl->AddRectFilledMultiColor(ImVec2(sx - 24.f, mn.y), ImVec2(sx, mx.y), 0,
                                Fade(IM_COL32(255, 255, 255, 70), alpha),
                                Fade(IM_COL32(255, 255, 255, 70), alpha), 0);
    dl->AddRectFilledMultiColor(ImVec2(sx, mn.y), ImVec2(sx + 24.f, mx.y),
                                Fade(IM_COL32(255, 255, 255, 70), alpha), 0, 0,
                                Fade(IM_COL32(255, 255, 255, 70), alpha));
    dl->PopClipRect();
}

void Sparkline(ImDrawList* dl, ImVec2 mn, ImVec2 mx, const std::vector<float>& d, float scroll, ImU32 colr,
               float alpha, float reveal) {
    int n = (int)d.size();
    if (n < 2)
        return;
    float lo = d[0], hi = d[0];
    for (float x : d) {
        lo = std::min(lo, x);
        hi = std::max(hi, x);
    }
    float span = std::max(hi - lo, 1e-3f);
    float W = mx.x - mn.x, H = mx.y - mn.y;
    // n-2 visible segments; one extra sample scrolls in
    float step = W / (float)(n - 2);
    dl->PushClipRect(ImVec2(mn.x, mn.y - 4.f), ImVec2(mn.x + W * Clamp01(reveal) + 0.5f, mx.y + 4.f), true);
    std::vector<ImVec2> pts(n);
    for (int i = 0; i < n; i++) {
        float x = mn.x + (i - 1 + (1.f - scroll)) * step;
        float y = mx.y - 3.f - ((d[i] - lo) / span) * (H - 8.f);
        pts[i] = ImVec2(x, y);
    }
    // gradient fill under the line (quad per segment)
    ImVec2 uv = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    ImU32 top = Fade(colr, alpha * 0.30f), bot = Fade(colr, 0.f);
    dl->PrimReserve(6 * (n - 1), 4 * (n - 1));
    for (int i = 0; i + 1 < n; i++) {
        ImDrawIdx b = (ImDrawIdx)dl->_VtxCurrentIdx;
        dl->PrimWriteVtx(pts[i], uv, top);
        dl->PrimWriteVtx(pts[i + 1], uv, top);
        dl->PrimWriteVtx(ImVec2(pts[i + 1].x, mx.y), uv, bot);
        dl->PrimWriteVtx(ImVec2(pts[i].x, mx.y), uv, bot);
        dl->PrimWriteIdx(b);
        dl->PrimWriteIdx(b + 1);
        dl->PrimWriteIdx(b + 2);
        dl->PrimWriteIdx(b);
        dl->PrimWriteIdx(b + 2);
        dl->PrimWriteIdx(b + 3);
    }
    dl->AddPolyline(pts.data(), n, Fade(colr, alpha), 0, 2.f);
    dl->PopClipRect();
    // end dot that follows the reveal
    if (reveal >= 0.999f) {
        ImVec2 e = pts[n - 1];
        e.x = std::min(e.x, mx.x);
        dl->AddCircleFilled(e, 3.2f, Fade(colr, alpha), 14);
        dl->AddCircle(e, 3.2f + 3.f * (0.5f + 0.5f * std::sin((float)ImGui::GetTime() * 3.f)),
                      Fade(colr, alpha * 0.35f), 16, 1.2f);
    }
}

void StatusDot(ImDrawList* dl, ImVec2 c, float r, ImU32 colr, float alpha) {
    float t = (float)ImGui::GetTime();
    float ph = std::fmod(t * 0.9f, 1.f);
    dl->AddCircle(c, r + ph * r * 2.2f, Fade(colr, (1.f - ph) * 0.55f * alpha), 24, 1.6f);
    dl->AddCircleFilled(c, r, Fade(colr, alpha), 20);
}

void Avatar(ImDrawList* dl, ImVec2 c, float r, ImU32 colr, const char* letter, float alpha) {
    dl->AddCircleFilled(c, r, Fade(colr, alpha), 28);
    dl->AddCircle(c, r, Fade(IM_COL32(255, 255, 255, 40), alpha), 28, 1.f);
    ImFont* f = r >= 16.f ? F.body : F.small;
    TxtC(dl, f, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), Fade(IM_COL32(255, 255, 255, 255), alpha),
         letter);
}

// Toasts
struct ToastItem {
    std::string msg;
    bool good;
    double t0;
    float y = -1.f;
};

static std::vector<ToastItem>& Toasts() {
    static std::vector<ToastItem> t;
    return t;
}

void Toast(const std::string& msg, bool good) {
    Toasts().push_back({msg, good, ImGui::GetTime(), -1.f});
}

void DrawToasts(ImVec2 ds) {
    auto& T = Toasts();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    double now = ImGui::GetTime();
    float y = ds.y - 28.f;
    for (int i = (int)T.size() - 1; i >= 0; i--) {
        ToastItem& t = T[i];
        float age = (float)(now - t.t0), life = 3.6f;
        if (age > life) {
            T.erase(T.begin() + i);
            continue;
        }
        float in = EaseOutBack(age / 0.45f), out = Clamp01((age - (life - 0.35f)) / 0.35f);
        float a = Clamp01(age / 0.2f) * (1.f - out);
        float w = TextSz(F.body, t.msg.c_str()).x + 78.f, h = 52.f;
        float x1 = ds.x - 28.f + (1.f - in) * 60.f + out * 40.f;
        float yy = y - h;
        if (t.y < 0)
            t.y = yy + 30.f;
        t.y = Approach(t.y, yy, 16.f, ImGui::GetIO().DeltaTime);
        ImVec2 mn(x1 - w, t.y), mx(x1, t.y + h);
        ImU32 ac = t.good ? col::good : col::accent;
        GlowRect(dl, mn, mx, 12.f, ac, 18.f, 0.30f * a);
        dl->AddRectFilled(mn, mx, Fade(col::cardHi, a), Corner(12.f));
        dl->AddRect(mn, mx, Fade(Mix(col::border, ac, 0.7f), a), Corner(12.f), 0, 1.f);
        dl->AddRectFilled(ImVec2(mn.x, mn.y + 12.f), ImVec2(mn.x + 3.f, mx.y - 12.f), Fade(ac, a), 2.f);
        dl->AddCircleFilled(ImVec2(mn.x + 30.f, (mn.y + mx.y) * .5f), 12.f,
                            Fade(Mix(col::card, ac, 0.25f), a), 20);
        DrawIcon(dl, t.good ? Icon::Check : Icon::Alert, ImVec2(mn.x + 30.f, (mn.y + mx.y) * .5f), 13.f,
                 Fade(ac, a), 1.8f);
        Txt(dl, F.body, ImVec2(mn.x + 54.f, (mn.y + mx.y) * .5f - TextSz(F.body, t.msg.c_str()).y * .5f),
            Fade(col::text, a), t.msg.c_str());
        y -= (h + 10.f) * (1.f - out);
    }
}

}  // namespace vg
