#include "logo.h"
#include <algorithm>
#include <cmath>
#include "theme.h"
#include "widgets.h"

namespace vg {

namespace {
// The V on a 0..1 square: two arms that meet in the middle, like a folded ribbon.
const ImVec2 kLeft[4] = {{0.150f, 0.215f}, {0.365f, 0.215f}, {0.500f, 0.570f}, {0.500f, 0.835f}};
const ImVec2 kRight[4] = {{0.850f, 0.215f}, {0.635f, 0.215f}, {0.500f, 0.570f}, {0.500f, 0.835f}};
const float kTop = 0.215f, kBottom = 0.835f;
const float kTile = 0.23f;

bool Inside(const ImVec2* p, float x, float y) {
    bool in = false;
    for (int i = 0, j = 3; i < 4; j = i++)
        if ((p[i].y > y) != (p[j].y > y) && x < (p[j].x - p[i].x) * (y - p[i].y) / (p[j].y - p[i].y) + p[i].x)
            in = !in;
    return in;
}

// distance to the edge of the rounded tile; negative = inside
float TileEdge(float x, float y, float margin) {
    float half = 0.5f - margin, r = kTile - margin * 0.6f;
    float dx = std::max(std::fabs(x - 0.5f) - half + r, 0.f),
          dy = std::max(std::fabs(y - 0.5f) - half + r, 0.f);
    float inner = std::max(std::fabs(x - 0.5f), std::fabs(y - 0.5f)) - half;
    return dx > 0.f || dy > 0.f ? std::sqrt(dx * dx + dy * dy) - r : inner;
}

ImU32 LeftArm(ImU32 light, ImU32 accent, float t) {
    return Mix(light, accent, t);
}

ImU32 RightArm(ImU32 accent, ImU32 dark, float t) {
    return Mix(accent, Mix(accent, dark, 0.75f), t);
}
}  // namespace

std::vector<unsigned char> LogoPixels(int size, ImU32 light, ImU32 accent, ImU32 dark) {
    std::vector<unsigned char> out((size_t)size * size * 4, 0);
    const int N = 8;
    // small icons get a bigger V and no rim, so it stays readable in the taskbar
    const bool tiny = size <= 24;
    const float grow = tiny ? 1.22f : 1.f, margin = tiny ? 0.f : 0.03f, rim = tiny ? 0.f : 0.016f;
    const ImU32 black = IM_COL32(8, 6, 9, 255);
    const ImU32 tileTop = Mix(black, dark, 0.62f), tileBottom = Mix(black, dark, 0.14f),
                edge = Mix(dark, accent, 0.45f);
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            float sum[4] = {0, 0, 0, 0};
            for (int s = 0; s < N * N; s++) {
                float u = (x + (s % N + 0.5f) / N) / size, v = (y + (s / N + 0.5f) / N) / size;
                float d = TileEdge(u, v, margin);
                if (d > 0.f)
                    continue;
                ImU32 c = d > -rim ? edge : Mix(tileTop, tileBottom, v);
                float lx = (u - 0.5f) / grow + 0.5f, ly = (v - 0.525f) / grow + 0.525f;
                float t = Clamp01((ly - kTop) / (kBottom - kTop));
                if (Inside(kLeft, lx, ly))
                    c = LeftArm(light, accent, t);
                else if (Inside(kRight, lx, ly))
                    c = RightArm(accent, dark, t);
                sum[0] += (float)((c >> IM_COL32_R_SHIFT) & 255);
                sum[1] += (float)((c >> IM_COL32_G_SHIFT) & 255);
                sum[2] += (float)((c >> IM_COL32_B_SHIFT) & 255);
                sum[3] += 1.f;
            }
            unsigned char* p = &out[((size_t)y * size + x) * 4];
            if (sum[3] == 0.f)
                continue;
            for (int k = 0; k < 3; k++)
                p[k] = (unsigned char)(sum[k] / sum[3] + 0.5f);
            p[3] = (unsigned char)(sum[3] * 255.f / (N * N) + 0.5f);
        }
    return out;
}

void DrawLogo(ImDrawList* dl, ImVec2 c, float size) {
    // the V alone fills the space here: there is no tile around it
    const float k = size / 0.70f;
    auto at = [&](const ImVec2& p) {
        return ImVec2(c.x + (p.x - 0.5f) * k, c.y + (p.y - 0.525f) * k);
    };
    auto arm = [&](const ImVec2* shape, ImU32 top, ImU32 bottom) {
        ImVec2 p[4];
        for (int i = 0; i < 4; i++)
            p[i] = at(shape[i]);
        int from = dl->VtxBuffer.Size;
        // both arms have to go round clockwise for smooth edges
        if (shape == kRight)
            std::reverse(p, p + 4);
        dl->AddConvexPolyFilled(p, 4, IM_COL32_WHITE);
        float y0 = at(ImVec2(0, kTop)).y, y1 = at(ImVec2(0, kBottom)).y;
        for (int i = from; i < dl->VtxBuffer.Size; i++) {
            ImDrawVert& v = dl->VtxBuffer[i];
            ImU32 col = Mix(top, bottom, Clamp01((v.pos.y - y0) / (y1 - y0)));
            v.col = (col & ~IM_COL32_A_MASK) | (v.col & IM_COL32_A_MASK);
        }
    };
    arm(kLeft, col::accentHi, col::accent);
    arm(kRight, col::accent, Mix(col::accent, col::accentDim, 0.75f));
}

}  // namespace vg
