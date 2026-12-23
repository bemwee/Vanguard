#include "icons.h"
#include <cmath>
#include <initializer_list>

namespace vg {

void DrawIcon(ImDrawList* dl, Icon ic, ImVec2 c, float size, ImU32 col, float th) {
    const float u = size * 0.5f;
    auto P = [&](float x, float y) {
        return ImVec2(c.x + x * u, c.y + y * u);
    };
    auto line = [&](float x1, float y1, float x2, float y2) {
        dl->AddLine(P(x1, y1), P(x2, y2), col, th);
    };
    auto poly = [&](std::initializer_list<ImVec2> pts, bool closed) {
        for (const ImVec2& p : pts)
            dl->PathLineTo(P(p.x, p.y));
        dl->PathStroke(col, closed ? ImDrawFlags_Closed : 0, th);
    };
    auto rect = [&](float x1, float y1, float x2, float y2, float r) {
        dl->AddRect(P(x1, y1), P(x2, y2), col, r * u, 0, th);
    };
    auto circ = [&](float x, float y, float r) {
        dl->AddCircle(P(x, y), r * u, col, 28, th);
    };
    auto dot = [&](float x, float y, float r) {
        dl->AddCircleFilled(P(x, y), r * u, col, 16);
    };
    const float PI = 3.14159265f;

    switch (ic) {
        case Icon::None:
            break;
        case Icon::Dashboard:
            rect(-0.85f, -0.85f, -0.1f, -0.1f, 0.2f);
            rect(0.1f, -0.85f, 0.85f, -0.1f, 0.2f);
            rect(-0.85f, 0.1f, -0.1f, 0.85f, 0.2f);
            rect(0.1f, 0.1f, 0.85f, 0.85f, 0.2f);
            break;
        case Icon::Bots:
            rect(-0.8f, -0.3f, 0.8f, 0.85f, 0.3f);
            line(0, -0.3f, 0, -0.72f);
            dot(0, -0.82f, 0.13f);
            dot(-0.33f, 0.2f, 0.13f);
            dot(0.33f, 0.2f, 0.13f);
            line(-0.25f, 0.6f, 0.25f, 0.6f);
            break;
        case Icon::Modules:
            poly(
                {{0, -0.95f}, {0.82f, -0.48f}, {0.82f, 0.48f}, {0, 0.95f}, {-0.82f, 0.48f}, {-0.82f, -0.48f}},
                true);
            poly({{-0.82f, -0.48f}, {0, 0}, {0.82f, -0.48f}}, false);
            line(0, 0, 0, 0.95f);
            break;
        case Icon::Shield:
            poly({{0, -0.95f},
                  {0.8f, -0.62f},
                  {0.8f, 0.1f},
                  {0.6f, 0.52f},
                  {0, 0.95f},
                  {-0.6f, 0.52f},
                  {-0.8f, 0.1f},
                  {-0.8f, -0.62f}},
                 true);
            poly({{-0.3f, 0.02f}, {-0.07f, 0.27f}, {0.34f, -0.22f}}, false);
            break;
        case Icon::Wrench:
            line(-0.8f, 0.8f, 0.2f, -0.2f);
            circ(0.45f, -0.45f, 0.42f);
            dot(0.45f, -0.45f, 0.12f);
            break;
        case Icon::Folder:
            poly({{-0.9f, -0.55f},
                  {-0.3f, -0.55f},
                  {-0.05f, -0.28f},
                  {0.9f, -0.28f},
                  {0.9f, 0.7f},
                  {-0.9f, 0.7f}},
                 true);
            break;
        case Icon::Alert:
            poly({{0, -0.85f}, {0.92f, 0.75f}, {-0.92f, 0.75f}}, true);
            line(0, -0.25f, 0, 0.22f);
            dot(0, 0.5f, 0.09f);
            break;
        case Icon::Chat:
            rect(-0.9f, -0.72f, 0.9f, 0.35f, 0.35f);
            poly({{-0.45f, 0.35f}, {-0.55f, 0.88f}, {0.12f, 0.35f}}, false);
            break;
        case Icon::Hash:
            line(-0.3f, -0.8f, -0.5f, 0.8f);
            line(0.5f, -0.8f, 0.3f, 0.8f);
            line(-0.85f, -0.3f, 0.85f, -0.3f);
            line(-0.85f, 0.3f, 0.85f, 0.3f);
            break;
        case Icon::Users:
            circ(-0.3f, -0.4f, 0.3f);
            dl->PathArcTo(P(-0.3f, 0.9f), 0.7f * u, PI * 1.12f, PI * 1.88f, 16);
            dl->PathStroke(col, 0, th);
            dl->PathArcTo(P(0.5f, -0.3f), 0.24f * u, -PI * 0.5f, PI * 0.5f, 12);
            dl->PathStroke(col, 0, th);
            dl->PathArcTo(P(0.55f, 0.75f), 0.5f * u, PI * 1.2f, PI * 1.85f, 12);
            dl->PathStroke(col, 0, th);
            break;
        case Icon::List:
            for (int i = -1; i <= 1; i++) {
                dot(-0.8f, i * 0.6f, 0.1f);
                line(-0.4f, i * 0.6f, 0.9f, i * 0.6f);
            }
            break;
        case Icon::Bolt:
            poly({{0.2f, -0.95f}, {-0.6f, 0.15f}, {0, 0.15f}, {-0.2f, 0.95f}, {0.6f, -0.2f}, {0, -0.2f}},
                 true);
            break;
        case Icon::Buttons:
            rect(-0.9f, -0.42f, 0.9f, 0.42f, 0.4f);
            line(-0.4f, 0, 0.4f, 0);
            break;
        case Icon::Database:
            dl->AddEllipse(P(0, -0.58f), ImVec2(0.8f * u, 0.32f * u), col, 0, 24, th);
            line(-0.8f, -0.58f, -0.8f, 0.58f);
            line(0.8f, -0.58f, 0.8f, 0.58f);
            dl->PathEllipticalArcTo(P(0, 0.58f), ImVec2(0.8f * u, 0.32f * u), 0, 0, PI, 20);
            dl->PathStroke(col, 0, th);
            dl->PathEllipticalArcTo(P(0, 0.0f), ImVec2(0.8f * u, 0.32f * u), 0, 0, PI, 20);
            dl->PathStroke(col, 0, th);
            break;
        case Icon::User:
            circ(0, -0.35f, 0.38f);
            dl->PathArcTo(P(0, 1.0f), 0.8f * u, PI * 1.1f, PI * 1.9f, 18);
            dl->PathStroke(col, 0, th);
            break;
        case Icon::Play:
            dl->PathLineTo(P(-0.55f, -0.8f));
            dl->PathLineTo(P(0.8f, 0.f));
            dl->PathLineTo(P(-0.55f, 0.8f));
            dl->PathStroke(col, ImDrawFlags_Closed, th);
            break;
        case Icon::Note:
            dot(-0.45f, 0.6f, 0.28f);
            dot(0.55f, 0.4f, 0.28f);
            line(-0.2f, 0.6f, -0.2f, -0.65f);
            line(0.8f, 0.4f, 0.8f, -0.85f);
            line(-0.2f, -0.65f, 0.8f, -0.85f);
            break;
        case Icon::Pause:
            line(-0.35f, -0.7f, -0.35f, 0.7f);
            line(0.35f, -0.7f, 0.35f, 0.7f);
            break;
        case Icon::Skip:
            dl->PathLineTo(P(-0.65f, -0.7f));
            dl->PathLineTo(P(0.4f, 0.f));
            dl->PathLineTo(P(-0.65f, 0.7f));
            dl->PathStroke(col, ImDrawFlags_Closed, th);
            line(0.7f, -0.7f, 0.7f, 0.7f);
            break;
        case Icon::Info:
            circ(0, 0, 0.85f);
            line(0, -0.05f, 0, 0.45f);
            dl->AddCircleFilled(P(0, -0.38f), th * .8f, col, 10);
            break;
        case Icon::Signal:
            line(-0.75f, 0.8f, -0.75f, 0.3f);
            line(-0.25f, 0.8f, -0.25f, 0.0f);
            line(0.25f, 0.8f, 0.25f, -0.4f);
            line(0.75f, 0.8f, 0.75f, -0.85f);
            break;
        case Icon::Brush:
            line(0.85f, -0.85f, -0.1f, 0.1f);
            circ(-0.42f, 0.48f, 0.4f);
            break;
        case Icon::Key:
            circ(-0.42f, 0.38f, 0.4f);
            line(-0.15f, 0.12f, 0.85f, -0.88f);
            line(0.52f, -0.52f, 0.85f, -0.2f);
            line(0.25f, -0.25f, 0.52f, 0.02f);
            break;
        case Icon::Crown:
            poly({{-0.9f, 0.65f},
                  {-0.9f, -0.5f},
                  {-0.42f, 0.08f},
                  {0, -0.72f},
                  {0.42f, 0.08f},
                  {0.9f, -0.5f},
                  {0.9f, 0.65f}},
                 true);
            break;
        case Icon::Mail:
            rect(-0.9f, -0.6f, 0.9f, 0.6f, 0.2f);
            poly({{-0.88f, -0.45f}, {0, 0.2f}, {0.88f, -0.45f}}, false);
            break;
        case Icon::Gear: {
            circ(0, 0, 0.55f);
            circ(0, 0, 0.2f);
            for (int i = 0; i < 8; i++) {
                float a = i * PI / 4;
                float ca = std::cos(a), sa = std::sin(a);
                dl->AddLine(P(ca * 0.62f, sa * 0.62f), P(ca * 0.92f, sa * 0.92f), col, th + 0.8f);
            }
            break;
        }
        case Icon::Close:
            line(-0.6f, -0.6f, 0.6f, 0.6f);
            line(0.6f, -0.6f, -0.6f, 0.6f);
            break;
        case Icon::Minus:
            line(-0.7f, 0, 0.7f, 0);
            break;
        case Icon::Check:
            poly({{-0.7f, 0.05f}, {-0.2f, 0.55f}, {0.75f, -0.5f}}, false);
            break;
        case Icon::Plus:
            line(-0.7f, 0, 0.7f, 0);
            line(0, -0.7f, 0, 0.7f);
            break;
        case Icon::Search:
            circ(-0.2f, -0.2f, 0.55f);
            line(0.2f, 0.2f, 0.85f, 0.85f);
            break;
        case Icon::Copy:
            rect(-0.2f, -0.2f, 0.85f, 0.85f, 0.2f);
            poly({{-0.5f, 0.5f}, {-0.85f, 0.5f}, {-0.85f, -0.85f}, {0.5f, -0.85f}, {0.5f, -0.5f}}, false);
            break;
        case Icon::Download:
            line(0, -0.8f, 0, 0.4f);
            poly({{-0.45f, -0.05f}, {0, 0.45f}, {0.45f, -0.05f}}, false);
            line(-0.8f, 0.85f, 0.8f, 0.85f);
            break;
        case Icon::Cpu:
            rect(-0.5f, -0.5f, 0.5f, 0.5f, 0.15f);
            rect(-0.2f, -0.2f, 0.2f, 0.2f, 0.05f);
            for (int i = -1; i <= 1; i += 2)
                for (float k : {-0.25f, 0.25f}) {
                    line(k, i * 0.5f, k, i * 0.85f);
                    line(i * 0.5f, k, i * 0.85f, k);
                }
            break;
        case Icon::Memory:
            rect(-0.9f, -0.45f, 0.9f, 0.4f, 0.15f);
            for (float k : {-0.5f, 0.0f, 0.5f})
                line(k, -0.2f, k, 0.15f);
            for (float k : {-0.6f, -0.2f, 0.2f, 0.6f})
                line(k, 0.4f, k, 0.75f);
            break;
        case Icon::Clock:
            circ(0, 0, 0.88f);
            poly({{0, -0.5f}, {0, 0}, {0.4f, 0.25f}}, false);
            break;
        case Icon::Server:
            rect(-0.85f, -0.85f, 0.85f, -0.1f, 0.2f);
            rect(-0.85f, 0.1f, 0.85f, 0.85f, 0.2f);
            dot(-0.5f, -0.48f, 0.09f);
            dot(-0.5f, 0.48f, 0.09f);
            break;
        case Icon::Chevron:
            poly({{-0.55f, -0.25f}, {0, 0.3f}, {0.55f, -0.25f}}, false);
            break;
        case Icon::Arrow:
            line(-0.7f, 0, 0.7f, 0);
            poly({{0.2f, -0.5f}, {0.7f, 0}, {0.2f, 0.5f}}, false);
            break;
        case Icon::Restore:
            dl->PathArcTo(P(0, 0), 0.75f * u, -PI * 0.15f, PI * 1.45f, 24);
            dl->PathStroke(col, 0, th);
            poly({{-0.78f, -0.45f}, {-0.58f, 0.0f}, {-0.2f, -0.35f}}, false);
            break;
        case Icon::Activity:
            poly(
                {{-0.95f, 0.1f}, {-0.45f, 0.1f}, {-0.2f, -0.7f}, {0.2f, 0.75f}, {0.45f, 0.1f}, {0.95f, 0.1f}},
                false);
            break;
        case Icon::Ban:
            circ(0, 0, 0.85f);
            line(-0.6f, -0.6f, 0.6f, 0.6f);
            break;
        case Icon::Square:
            rect(-0.7f, -0.7f, 0.7f, 0.7f, 0.15f);
            break;
    }
}

}  // namespace vg
