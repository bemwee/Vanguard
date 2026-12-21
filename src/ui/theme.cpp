#include "theme.h"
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
    st.FrameRounding = 8;
    st.ChildRounding = 12;
    st.PopupRounding = 10;
    st.WindowRounding = 0;
    st.ScrollbarRounding = 8;
    st.GrabRounding = 6;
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
        ApplyStyle();
        return true;
    }
    return false;
}

// namespace vg
}  // namespace vg
