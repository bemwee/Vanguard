#include "theme.h"
#include "anim.h"
#include <string>

extern const unsigned int RobotoMedium_compressed_size;
extern const unsigned char RobotoMedium_compressed_data[];

namespace vg {

Fonts F;

void LoadFonts(float s) {
    ImGuiIO& io = ImGui::GetIO();
    // Latin (+ accents), Greek, Cyrillic and the usual punctuation and arrows - names and messages from
    // Discord use them all the time
    static const ImWchar ranges[] = {0x0020, 0x024F, 0x0370, 0x03FF, 0x0400, 0x052F, 0x2010,
                                     0x205E, 0x2190, 0x2193, 0x2212, 0x2212, 0};
    auto add = [&](float px) {
        ImFontConfig c;
        c.GlyphRanges = ranges;
        c.OversampleH = 3;
        c.OversampleV = 2;
        c.PixelSnapH = false;
        return io.Fonts->AddFontFromMemoryCompressedTTF(RobotoMedium_compressed_data,
                                                        (int)RobotoMedium_compressed_size, px * s, &c);
    };
    F.body = add(16);
    F.small = add(13);
    F.mid = add(19);
    F.title = add(32);
    F.big = add(42);
}

static ImVec4 V(ImU32 c) {
    return ImGui::ColorConvertU32ToFloat4(c);
}

static const ShapeDef kShapes[] = {
    {"classic", "Classic", 1.f}, {"round", "Round", 1.7f}, {"square", "Square", 0.f}};
static float g_round = 1.f;

const ShapeDef* Shapes(int* count) {
    if (count)
        *count = (int)(sizeof(kShapes) / sizeof(kShapes[0]));
    return kShapes;
}

bool ApplyShape(const char* key) {
    for (const ShapeDef& s : kShapes) {
        if (std::string(s.key) != (key ? key : ""))
            continue;
        g_round = s.round;
        ApplyStyle();
        return true;
    }
    return false;
}

float Corner(float r) {
    return r * g_round;
}

ImU32 TextOn(ImU32 fill) {
    float r = (float)((fill >> IM_COL32_R_SHIFT) & 255), g = (float)((fill >> IM_COL32_G_SHIFT) & 255),
          b = (float)((fill >> IM_COL32_B_SHIFT) & 255);
    return r * 0.299f + g * 0.587f + b * 0.114f > 152.f ? IM_COL32(18, 14, 16, 255)
                                                        : IM_COL32(255, 255, 255, 255);
}

void ApplyStyle() {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    st.WindowPadding = ImVec2(0, 0);
    st.FramePadding = ImVec2(12, 8);
    st.ItemSpacing = ImVec2(10, 10);
    st.WindowBorderSize = 0;
    st.ChildBorderSize = 0;
    st.FrameBorderSize = 0;
    st.PopupBorderSize = 1;
    st.FrameRounding = Corner(8);
    st.ChildRounding = Corner(12);
    st.PopupRounding = Corner(10);
    st.WindowRounding = 0;
    st.ScrollbarRounding = Corner(8);
    st.GrabRounding = Corner(6);
    st.ScrollbarSize = 8;
    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = V(col::text);
    c[ImGuiCol_TextDisabled] = V(col::textMute);
    c[ImGuiCol_WindowBg] = V(col::bg);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = V(col::cardHi);
    c[ImGuiCol_Border] = V(col::border);
    c[ImGuiCol_FrameBg] = V(col::card);
    c[ImGuiCol_FrameBgHovered] = V(col::cardHi);
    c[ImGuiCol_FrameBgActive] = V(col::cardHi);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = V(col::accentDim);
    c[ImGuiCol_ScrollbarGrabHovered] = V(col::accent);
    c[ImGuiCol_ScrollbarGrabActive] = V(col::accentHi);
    c[ImGuiCol_CheckMark] = V(col::accentHi);
    c[ImGuiCol_Header] = V(col::accentDim);
    c[ImGuiCol_HeaderHovered] = V(col::accent);
    c[ImGuiCol_HeaderActive] = V(col::accentHi);
    c[ImGuiCol_Button] = V(col::cardHi);
    c[ImGuiCol_ButtonHovered] = V(col::accentDim);
    c[ImGuiCol_ButtonActive] = V(col::accent);
}

static const ThemeDef kThemes[] = {
    {"crimson", "Crimson", IM_COL32(232, 57, 77, 255), IM_COL32(255, 112, 128, 255),
     IM_COL32(110, 30, 42, 255), IM_COL32(150, 52, 66, 255), IM_COL32(58, 28, 34, 255),
     IM_COL32(11, 6, 8, 255), IM_COL32(15, 8, 10, 255), IM_COL32(21, 12, 15, 255), IM_COL32(30, 16, 20, 255)},
    {"violet", "Violet", IM_COL32(146, 92, 255, 255), IM_COL32(186, 150, 255, 255),
     IM_COL32(60, 36, 110, 255), IM_COL32(92, 62, 170, 255), IM_COL32(36, 28, 58, 255),
     IM_COL32(8, 6, 13, 255), IM_COL32(11, 8, 18, 255), IM_COL32(16, 12, 26, 255), IM_COL32(24, 18, 38, 255)},
    {"ocean", "Ocean", IM_COL32(56, 139, 255, 255), IM_COL32(120, 180, 255, 255), IM_COL32(24, 56, 110, 255),
     IM_COL32(48, 96, 170, 255), IM_COL32(26, 38, 58, 255), IM_COL32(6, 9, 14, 255), IM_COL32(8, 12, 19, 255),
     IM_COL32(12, 17, 27, 255), IM_COL32(18, 25, 40, 255)},
    {"emerald", "Emerald", IM_COL32(46, 194, 126, 255), IM_COL32(110, 225, 170, 255),
     IM_COL32(20, 84, 56, 255), IM_COL32(40, 130, 92, 255), IM_COL32(24, 48, 38, 255),
     IM_COL32(6, 12, 9, 255), IM_COL32(8, 16, 12, 255), IM_COL32(12, 22, 17, 255), IM_COL32(17, 32, 25, 255)},
    {"amber", "Amber", IM_COL32(245, 158, 40, 255), IM_COL32(255, 196, 100, 255), IM_COL32(112, 70, 16, 255),
     IM_COL32(170, 112, 32, 255), IM_COL32(58, 42, 24, 255), IM_COL32(13, 9, 5, 255),
     IM_COL32(18, 12, 7, 255), IM_COL32(26, 18, 11, 255), IM_COL32(38, 27, 16, 255)},
    {"rose", "Rose", IM_COL32(240, 84, 160, 255), IM_COL32(255, 140, 200, 255), IM_COL32(110, 32, 76, 255),
     IM_COL32(170, 56, 116, 255), IM_COL32(58, 28, 46, 255), IM_COL32(13, 6, 10, 255),
     IM_COL32(18, 8, 14, 255), IM_COL32(26, 12, 19, 255), IM_COL32(38, 18, 28, 255)},
    {"teal", "Teal", IM_COL32(30, 200, 210, 255), IM_COL32(110, 230, 235, 255), IM_COL32(16, 86, 92, 255),
     IM_COL32(36, 140, 148, 255), IM_COL32(22, 48, 50, 255), IM_COL32(5, 11, 12, 255),
     IM_COL32(7, 15, 16, 255), IM_COL32(11, 22, 24, 255), IM_COL32(16, 32, 35, 255)},
    {"graphite", "Graphite", IM_COL32(190, 190, 200, 255), IM_COL32(230, 230, 240, 255),
     IM_COL32(70, 70, 80, 255), IM_COL32(110, 110, 124, 255), IM_COL32(44, 44, 52, 255),
     IM_COL32(9, 9, 11, 255), IM_COL32(13, 13, 16, 255), IM_COL32(19, 19, 23, 255),
     IM_COL32(28, 28, 33, 255)},
    {"blurple", "Blurple", IM_COL32(88, 101, 242, 255), IM_COL32(155, 163, 247, 255),
     IM_COL32(40, 45, 109, 255), IM_COL32(58, 67, 160, 255), IM_COL32(34, 36, 59, 255),
     IM_COL32(6, 7, 11, 255), IM_COL32(9, 10, 15, 255), IM_COL32(14, 14, 22, 255), IM_COL32(20, 21, 31, 255)},
    {"sunset", "Sunset", IM_COL32(255, 107, 74, 255), IM_COL32(255, 166, 146, 255),
     IM_COL32(115, 48, 33, 255), IM_COL32(168, 71, 49, 255), IM_COL32(61, 37, 32, 255),
     IM_COL32(11, 7, 6, 255), IM_COL32(15, 10, 9, 255), IM_COL32(22, 15, 13, 255), IM_COL32(32, 21, 19, 255)},
    {"gold", "Gold", IM_COL32(232, 190, 70, 255), IM_COL32(241, 216, 144, 255), IM_COL32(104, 85, 32, 255),
     IM_COL32(153, 125, 46, 255), IM_COL32(57, 50, 31, 255), IM_COL32(10, 9, 6, 255),
     IM_COL32(15, 13, 9, 255), IM_COL32(21, 19, 13, 255), IM_COL32(30, 27, 18, 255)},
    {"lime", "Lime", IM_COL32(150, 214, 50, 255), IM_COL32(192, 230, 132, 255), IM_COL32(68, 96, 22, 255),
     IM_COL32(99, 141, 33, 255), IM_COL32(44, 54, 28, 255), IM_COL32(8, 10, 5, 255), IM_COL32(12, 14, 8, 255),
     IM_COL32(17, 20, 12, 255), IM_COL32(24, 29, 17, 255)},
    {"mint", "Mint", IM_COL32(120, 235, 190, 255), IM_COL32(174, 243, 216, 255), IM_COL32(54, 106, 85, 255),
     IM_COL32(79, 155, 125, 255), IM_COL32(39, 58, 50, 255), IM_COL32(7, 11, 9, 255),
     IM_COL32(10, 15, 13, 255), IM_COL32(15, 21, 19, 255), IM_COL32(22, 31, 27, 255)},
    {"ice", "Ice", IM_COL32(150, 205, 255, 255), IM_COL32(192, 225, 255, 255), IM_COL32(68, 92, 115, 255),
     IM_COL32(99, 135, 168, 255), IM_COL32(44, 53, 61, 255), IM_COL32(8, 10, 11, 255),
     IM_COL32(12, 14, 15, 255), IM_COL32(17, 20, 22, 255), IM_COL32(24, 28, 32, 255)},
    {"grape", "Grape", IM_COL32(190, 80, 230, 255), IM_COL32(216, 150, 240, 255), IM_COL32(85, 36, 103, 255),
     IM_COL32(125, 53, 152, 255), IM_COL32(50, 33, 57, 255), IM_COL32(9, 6, 10, 255),
     IM_COL32(13, 9, 15, 255), IM_COL32(19, 13, 21, 255), IM_COL32(27, 19, 30, 255)},
    {"coffee", "Coffee", IM_COL32(190, 135, 95, 255), IM_COL32(216, 183, 159, 255), IM_COL32(85, 61, 43, 255),
     IM_COL32(125, 89, 63, 255), IM_COL32(50, 42, 35, 255), IM_COL32(9, 8, 7, 255), IM_COL32(13, 11, 10, 255),
     IM_COL32(19, 16, 14, 255), IM_COL32(27, 23, 20, 255)},
    {"steel", "Steel", IM_COL32(110, 140, 175, 255), IM_COL32(168, 186, 207, 255), IM_COL32(49, 63, 79, 255),
     IM_COL32(73, 92, 116, 255), IM_COL32(38, 42, 48, 255), IM_COL32(7, 8, 9, 255), IM_COL32(10, 11, 12, 255),
     IM_COL32(15, 16, 18, 255), IM_COL32(21, 24, 26, 255)},
    {"black", "Black", IM_COL32(236, 236, 242, 255), IM_COL32(255, 255, 255, 255), IM_COL32(62, 62, 68, 255),
     IM_COL32(120, 120, 130, 255), IM_COL32(40, 40, 45, 255), IM_COL32(0, 0, 0, 255), IM_COL32(4, 4, 5, 255),
     IM_COL32(11, 11, 13, 255), IM_COL32(21, 21, 24, 255)},
};

const ThemeDef* Themes(int* count) {
    if (count)
        *count = (int)(sizeof(kThemes) / sizeof(kThemes[0]));
    return kThemes;
}

bool ApplyTheme(const char* key) {
    for (const ThemeDef& t : kThemes) {
        if (std::string(t.key) != (key ? key : ""))
            continue;
        col::accent = t.accent;
        col::accentHi = t.accentHi;
        col::accentDim = t.accentDim;
        col::borderHi = t.borderHi;
        col::border = t.border;
        col::bg = t.bg;
        col::sidebar = t.sidebar;
        col::card = t.card;
        col::cardHi = t.cardHi;
        // greys with a touch of the theme in them
        col::text = Mix(IM_COL32(243, 243, 245, 255), t.accentHi, 0.05f);
        col::textDim = Mix(IM_COL32(158, 158, 162, 255), t.accentHi, 0.12f);
        col::textMute = Mix(IM_COL32(98, 98, 104, 255), t.accentHi, 0.10f);
        ApplyStyle();
        return true;
    }
    return false;
}

}  // namespace vg
