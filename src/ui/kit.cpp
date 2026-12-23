#include "kit.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include "../core/util.h"
#include "imgui_internal.h"

namespace vg {
namespace ui {

namespace {
struct CardState {
    ImVec2 mn;
    float w = 0;
    ImDrawList* dl = nullptr;
    bool nested = false;
};

// left = x where each region's content starts
struct Layout {
    std::vector<float> stack{800.f};
    std::vector<float> left{0.f};
    std::vector<CardState> cards;
    float rowH = 36.f;
} L;

// the frame in which a list was closed with Esc
int escUsed = -1;

int ResizeCb(ImGuiInputTextCallbackData* d) {
    if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        std::string* s = (std::string*)d->UserData;
        s->resize((size_t)d->BufTextLen);
        d->Buf = s->data();
    }
    return 0;
}

ImVec2 Centre(ImVec2 a, ImVec2 b) {
    return ImVec2((a.x + b.x) * .5f, (a.y + b.y) * .5f);
}

/// registers a control and remembers it when it sticks out of its card (the tests look at that)
void Mark(const std::string& id, ImVec2 mn, ImVec2 mx) {
    DebugPoints()[id] = Centre(mn, mx);
    if (mx.x > L.left.back() + L.stack.back() + 2.f)
        DebugPoints().cut.insert(id);
}

float LabelW(const char* label) {
    return label && *label ? TextSz(F.small, label).x : 0.f;
}

void SmallLabel(const char* label, float w) {
    if (!label || !*label)
        return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Txt(dl, F.small, ImGui::GetCursorScreenPos(), Fade(col::textDim), label);
    // never narrower than the label, so a neighbour can't overlap it
    ImGui::Dummy(ImVec2(std::max(w, TextSz(F.small, label).x), F.small->FontSize + 1.f));
    // the label sits close to its field
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 6.f);
}
}  // namespace

void BeginFrame(float w) {
    L.stack.assign(1, std::max(80.f, w));
    L.left.assign(1, ImGui::GetCursorScreenPos().x);
    L.cards.clear();
}

float Avail() {
    return L.stack.back();
}

/// what is left of the row from the cursor to the region's right edge (= Avail() at the start of a line, less
/// after a SameLine())
float Room() {
    return std::max(40.f, std::min(Avail(), L.left.back() + Avail() - ImGui::GetCursorScreenPos().x));
}

void Wrap(float w) {
    ImGuiWindow* win = ImGui::GetCurrentWindow();
    float left = L.left.back(), x = win->DC.CursorPos.x;
    if (win->DC.IsSameLine && x > left + 1.f && x + w > left + Avail() + 1.f)
        ImGui::NewLine();
}

// Text
void Nudge(float px) {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    w->DC.CursorPos.y += px;
    w->DC.CursorPosPrevLine.y += px;
}

void Gap(float px) {
    ImGui::Dummy(ImVec2(1.f, std::max(0.f, px - 10.f)));
}

void Title(const char* title, const char* sub) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Txt(dl, F.title, ImGui::GetCursorScreenPos(), Fade(col::text), title);
    ImGui::Dummy(ImVec2(Avail(), F.title->FontSize + 2.f));
    if (sub && *sub)
        Note(sub);
    Gap(14.f);
}

void H2(const char* t) {
    Txt(ImGui::GetWindowDrawList(), F.mid, ImGui::GetCursorScreenPos(), Fade(col::text), t);
    ImGui::Dummy(ImVec2(Avail(), F.mid->FontSize + 2.f));
}

void Text(const std::string& t, ImU32 c, ImFont* f, float wrap) {
    if (!f)
        f = F.body;
    float w = wrap > 0 ? wrap : Room();
    ImVec2 p = ImGui::GetCursorScreenPos(), sz = f->CalcTextSizeA(f->FontSize, FLT_MAX, w, t.c_str());
    NoteSeen(t);
    ImGui::GetWindowDrawList()->AddText(f, f->FontSize, p, Fade(c), t.c_str(), nullptr, w);
    // as wide as the text really is, so a SameLine() puts the next thing right after it
    ImGui::Dummy(ImVec2(std::max(1.f, std::min(w, sz.x)), std::max(sz.y, 1.f)));
}

void Note(const std::string& t, ImU32 c) {
    Text(t, c, F.small);
}

static bool g_hidden = false;

void SetHidden(bool on) {
    g_hidden = on;
}

bool Hidden() {
    return g_hidden;
}

std::string Private(const std::string& s) {
    return g_hidden && !s.empty() ? "Hidden while you stream" : s;
}

void Mono(const std::string& t, ImU32 c) {
    float w = Room();
    std::string s = Fit(F.small, Private(t), w);
    Txt(ImGui::GetWindowDrawList(), F.small, ImGui::GetCursorScreenPos(), Fade(c), s.c_str());
    ImGui::Dummy(ImVec2(w, F.small->FontSize + 2.f));
}

void Rule() {
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x, p.y + 2.f), ImVec2(p.x + Avail(), p.y + 2.f),
                                        Fade(col::border), 1.f);
    ImGui::Dummy(ImVec2(Avail(), 4.f));
}

void Tag(const std::string& text, ImU32 c, const char* id) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 ts = TextSz(F.small, text.c_str()), p = ImGui::GetCursorScreenPos();
    ImVec2 mn = p, mx(p.x + ts.x + 20.f, p.y + 22.f);
    dl->AddRectFilled(mn, mx, Fade(Mix(col::card, c, 0.18f)), Corner(11.f));
    dl->AddRect(mn, mx, Fade(Mix(col::border, c, 0.55f)), Corner(11.f), 0, 1.f);
    Txt(dl, F.small, ImVec2(mn.x + 10.f, mn.y + 11.f - ts.y * .5f), Fade(c), text.c_str());
    ImGui::Dummy(ImVec2(mx.x - mn.x, mx.y - mn.y));
    if (id)
        Mark(id, mn, mx);
}

void Callout(const std::string& text, int kind) {
    ImU32 c = kind == 1 ? col::warn : kind == 2 ? col::accent : kind == 3 ? col::good : col::info;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float w = Avail(), tw = w - 52.f;
    ImVec2 sz = F.body->CalcTextSizeA(F.body->FontSize, FLT_MAX, tw, text.c_str()),
           p = ImGui::GetCursorScreenPos();
    ImVec2 mn = p, mx(p.x + w, p.y + sz.y + 24.f);
    dl->AddRectFilled(mn, mx, Fade(Mix(col::card, c, 0.12f)), Corner(10.f));
    dl->AddRect(mn, mx, Fade(Mix(col::border, c, 0.6f)), Corner(10.f), 0, 1.f);
    dl->AddRectFilled(ImVec2(mn.x, mn.y + 8.f), ImVec2(mn.x + 3.f, mx.y - 8.f), Fade(c), 2.f);
    ImVec2 ic(mn.x + 24.f, mn.y + 12.f + F.body->FontSize * .5f);
    // an "i" in a circle
    if (kind == 0) {
        dl->AddCircle(ic, 9.f, Fade(c), 20, 1.6f);
        dl->AddCircleFilled(ImVec2(ic.x, ic.y - 4.f), 1.3f, Fade(c), 8);
        dl->AddLine(ImVec2(ic.x, ic.y - 1.f), ImVec2(ic.x, ic.y + 5.f), Fade(c), 1.8f);
    } else
        DrawIcon(dl, kind == 3 ? Icon::Check : Icon::Alert, ic, 16.f, Fade(c), 1.7f);
    NoteSeen(text);
    dl->AddText(F.body, F.body->FontSize, ImVec2(mn.x + 44.f, mn.y + 12.f), Fade(col::text), text.c_str(),
                nullptr, tw);
    ImGui::Dummy(ImVec2(w, mx.y - mn.y));
}

// Structure
bool CardBegin(const char* id, const char* title, const char* sub, float width) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    CardState s;
    s.mn = ImGui::GetCursorScreenPos();
    s.w = width > 0 ? width : Avail();
    s.dl = dl;
    s.nested = !L.cards.empty();
    if (!s.nested) {
        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);
    }
    L.cards.push_back(s);
    const float pad = 20.f;
    ImGui::SetCursorScreenPos(ImVec2(s.mn.x + pad, s.mn.y + pad));
    ImGui::BeginGroup();
    ImGui::PushID(id);
    L.stack.push_back(std::max(40.f, s.w - 2 * pad));
    L.left.push_back(ImGui::GetCursorScreenPos().x);
    if (title && *title) {
        Txt(dl, F.mid, ImGui::GetCursorScreenPos(), Fade(col::text), title);
        ImGui::Dummy(ImVec2(Avail(), F.mid->FontSize + 2.f));
    }
    if (sub && *sub) {
        Note(sub);
    }
    return true;
}

void CardEnd() {
    if (L.cards.empty())
        return;
    CardState s = L.cards.back();
    L.cards.pop_back();
    L.stack.pop_back();
    ImGui::PopID();
    ImGui::EndGroup();
    float bottom = ImGui::GetItemRectMax().y + 20.f;
    ImVec2 mn = s.mn, mx(s.mn.x + s.w, std::max(bottom, mn.y + 40.f));
    if (!s.nested) {
        s.dl->ChannelsSetCurrent(0);
        Card(s.dl, mn, mx, 0.f);
        s.dl->ChannelsMerge();
    }
    ImGui::SetCursorScreenPos(mn);
    ImGui::Dummy(ImVec2(mx.x - mn.x, mx.y - mn.y));
}

std::vector<float> Columns(int n, float gap) {
    n = std::max(1, n);
    float w = std::floor((Avail() - gap * (float)(n - 1)) / (float)n);
    return std::vector<float>((size_t)n, std::max(60.f, w));
}

void ColumnBegin(float width) {
    ImGui::BeginGroup();
    L.stack.push_back(std::max(40.f, width));
    L.left.push_back(ImGui::GetCursorScreenPos().x);
}

void ColumnEnd() {
    if (L.stack.size() > 1) {
        L.stack.pop_back();
        L.left.pop_back();
    }
    ImGui::EndGroup();
}

float FillHeight(float reserve, float minH) {
    return std::max(minH, ImGui::GetWindowHeight() - ImGui::GetCursorPosY() + ImGui::GetScrollY() - reserve);
}

// Controls
bool Btn(const char* id, const char* label, Icon ic, BtnStyle st, bool enabled, float width) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float w = width > 0 ? width : TextSz(F.body, label).x + 44.f + (ic != Icon::None ? 26.f : 0.f);
    Wrap(w);
    ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + w, mn.y + 40.f);
    if (!enabled) {
        dl->AddRectFilled(mn, mx, Fade(col::card, 0.7f), Corner(10.f));
        dl->AddRect(mn, mx, Fade(col::border, 0.6f), Corner(10.f), 0, 1.f);
        TxtC(dl, F.body, mn, mx, Fade(col::textMute), label);
        // lets a test see that the button is there but switched off
        DebugPoints()[std::string(id) + "!off"] = Centre(mn, mx);
        ImGui::Dummy(ImVec2(w, 40.f));
        return false;
    }
    bool pressed = Button(dl, id, mn, mx, label, st, ic, 1.f);
    if (mx.x > L.left.back() + Avail() + 2.f)
        DebugPoints().cut.insert(id);
    return pressed;
}

bool Switch(const char* id, const char* label, bool* v, const char* hint) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float full = TextSz(F.body, label).x + 4.f;
    Wrap(full + 56.f);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool ch = Toggle(dl, id, p, v, 1.f);
    ImGui::SameLine(0.f, 12.f);
    // a long text goes on the next line instead of out of the card
    float lw = std::max(40.f, std::min(Room(), full));
    ImVec2 lp = ImGui::GetCursorScreenPos(), at(lp.x, p.y + 12.f - F.body->FontSize * .5f);
    float th = F.body->CalcTextSizeA(F.body->FontSize, FLT_MAX, lw, label).y;
    NoteSeen(label);
    dl->AddText(F.body, F.body->FontSize, at, Fade(col::text), label, nullptr, lw);
    ImGui::Dummy(ImVec2(lw, std::max(24.f, th + 6.f)));
    if (hint && *hint) {
        ImGui::Indent(56.f);
        L.stack.push_back(std::max(40.f, Avail() - 56.f));
        L.left.push_back(ImGui::GetCursorScreenPos().x);
        Note(hint, col::textMute);
        L.stack.pop_back();
        L.left.pop_back();
        ImGui::Unindent(56.f);
    }
    return ch;
}

bool Check(const char* id, const char* label, bool* v) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Wrap(TextSz(F.body, label).x + 34.f);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool ch = CheckBox(dl, id, p, v, 1.f);
    ImGui::SameLine(0.f, 10.f);
    ImVec2 lp = ImGui::GetCursorScreenPos();
    Txt(dl, F.body, ImVec2(lp.x, p.y + 10.f - F.body->FontSize * .5f), Fade(col::text), label);
    ImGui::Dummy(ImVec2(std::max(20.f, TextSz(F.body, label).x + 4.f), 20.f));
    return ch;
}

bool Input(const char* id, const char* label, std::string& v, const char* placeholder, float width,
           bool secret, bool enterReturns) {
    if (width > 0)
        Wrap(width);
    float w = width > 0 ? std::min(width, Room()) : Room();
    // label + field are one thing, so SameLine() lines up with the label's top
    ImGui::BeginGroup();
    SmallLabel(label, w);
    ImGui::PushID(id);
    ImGui::SetNextItemWidth(w);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_Border, Fade(col::border));
    ImGuiInputTextFlags fl = ImGuiInputTextFlags_CallbackResize |
                             (secret ? ImGuiInputTextFlags_Password : 0) |
                             (enterReturns ? ImGuiInputTextFlags_EnterReturnsTrue : 0);
    bool r = ImGui::InputTextWithHint("##in", placeholder ? placeholder : "", v.data(), v.capacity() + 1, fl,
                                      ResizeCb, &v);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    if (ImGui::IsItemActive())
        ImGui::GetWindowDrawList()->AddRect(mn, mx, Fade(col::accent), Corner(8.f), 0, 1.6f);
    else if (ImGui::IsItemHovered())
        ImGui::GetWindowDrawList()->AddRect(mn, mx, Fade(col::borderHi), Corner(8.f), 0, 1.f);
    Mark(id, mn, mx);
    ImGui::PopID();
    ImGui::EndGroup();
    return r;
}

bool InputMulti(const char* id, const char* label, std::string& v, float height, float width) {
    float w = width > 0 ? width : Room();
    ImGui::BeginGroup();
    SmallLabel(label, w);
    ImGui::PushID(id);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_Border, Fade(col::border));
    bool r = ImGui::InputTextMultiline("##in", v.data(), v.capacity() + 1, ImVec2(w, height),
                                       ImGuiInputTextFlags_CallbackResize, ResizeCb, &v);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    if (ImGui::IsItemActive())
        ImGui::GetWindowDrawList()->AddRect(mn, mx, Fade(col::accent), Corner(8.f), 0, 1.6f);
    Mark(id, mn, mx);
    ImGui::PopID();
    ImGui::EndGroup();
    return r;
}

bool Num(const char* id, const char* label, double& v, double lo, double hi, float width) {
    Wrap(std::max(width, LabelW(label)));
    ImGui::BeginGroup();
    SmallLabel(label, width);
    ImGui::PushID(id);
    ImGui::SetNextItemWidth(width);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_Border, Fade(col::border));
    bool ch = ImGui::InputDouble("##n", &v, 0.0, 0.0, "%.10g");
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    if (ImGui::IsItemActive())
        ImGui::GetWindowDrawList()->AddRect(mn, mx, Fade(col::accent), Corner(8.f), 0, 1.6f);
    Mark(id, mn, mx);
    if (ImGui::IsItemDeactivatedAfterEdit() && (v < lo || v > hi)) {
        v = std::min(hi, std::max(lo, v));
        ch = true;
    }
    ImGui::PopID();
    ImGui::EndGroup();
    return ch;
}

bool Select(const char* id, const char* label, int& index, const std::vector<std::string>& items,
            float width) {
    if (width > 0)
        Wrap(width);
    float w = width > 0 ? std::min(width, Room()) : Room();
    ImGui::BeginGroup();
    SmallLabel(label, w);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + w, mn.y + 36.f);
    bool hov = false;
    std::string pop = std::string("##sel_") + id;
    ImGui::PushID(id);
    bool opened = Hit("##sel", mn, mx, &hov);
    ImGui::PopID();
    // same ID stack as IsPopupOpen / BeginPopup below
    if (opened)
        ImGui::OpenPopup(pop.c_str());
    Mark(id, mn, mx);
    bool open = ImGui::IsPopupOpen(pop.c_str());
    dl->AddRectFilled(mn, mx, Fade(Mix(col::card, col::cardHi, hov ? 1.f : 0.f)), Corner(8.f));
    dl->AddRect(mn, mx, Fade(open ? col::accent : (hov ? col::borderHi : col::border)), Corner(8.f), 0,
                open ? 1.6f : 1.f);
    std::string cur =
        index >= 0 && index < (int)items.size() ? items[(size_t)index] : std::string("Pick one...");
    Txt(dl, F.body, ImVec2(mn.x + 12.f, mn.y + 18.f - F.body->FontSize * .5f),
        Fade(index >= 0 && index < (int)items.size() ? col::text : col::textMute),
        Fit(F.body, cur, w - 48.f).c_str());
    DrawIcon(dl, Icon::Chevron, ImVec2(mx.x - 20.f, mn.y + 18.f), 12.f, Fade(col::textDim), 1.6f);
    bool changed = false;
    // the list opens where there is room for it: below the field, or above it near the bottom of the window
    const float edge = 8.f, rowH = 34.f, screenH = ImGui::GetIO().DisplaySize.y;
    float want = std::max(46.f, std::min(360.f, (float)items.size() * rowH + 14.f));
    float below = screenH - edge - (mx.y + 4.f), above = mn.y - 4.f - edge;
    bool up = want > below && above > below;
    float ph = std::min(want, std::max(80.f, up ? above : below));
    ImGui::SetNextWindowPos(ImVec2(mn.x, up ? mn.y - 4.f - ph : mx.y + 4.f));
    ImGui::SetNextWindowSize(ImVec2(w, ph));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.f, 6.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_Border, col::borderHi);
    if (ImGui::BeginPopup(pop.c_str(), ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        ImDrawList* pd = ImGui::GetWindowDrawList();
        ImVec2 lp = ImGui::GetWindowPos();
        DebugPoints()[std::string(id) + ".top"] = lp;
        DebugPoints()[std::string(id) + ".end"] = ImVec2(lp.x + w, lp.y + ph);
        // narrower when there is a scrollbar
        float rowW = ImGui::GetContentRegionAvail().x;
        // start at the current choice, not at the top of a long list
        if (opened && index > 0)
            ImGui::SetScrollY((float)index * rowH - (ph - rowH) * .5f);
        if (items.empty()) {
            Txt(pd, F.body, ImGui::GetCursorScreenPos(), Fade(col::textMute), "Nothing to pick yet.");
            ImGui::Dummy(ImVec2(rowW, 28.f));
        }
        for (int i = 0; i < (int)items.size(); i++) {
            ImGui::PushID(i);
            ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + rowW, a.y + rowH);
            bool h2 = false;
            bool pick = Hit("##it", a, b, &h2);
            if (h2 || i == index)
                pd->AddRectFilled(a, b, Fade(h2 ? col::accentDim : col::cardHi), Corner(6.f));
            Txt(pd, F.body, ImVec2(a.x + 10.f, a.y + 17.f - F.body->FontSize * .5f),
                Fade(i == index ? col::accentHi : col::text),
                Fit(F.body, items[(size_t)i], rowW - 20.f).c_str());
            DebugPoints()[std::string(id) + "#" + std::to_string(i)] = Centre(a, b);
            DebugPoints()[std::string(id) + ":" + items[(size_t)i]] = Centre(a, b);
            ImGui::PopID();
            if (pick) {
                if (index != i)
                    changed = true;
                index = i;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    ImGui::SetCursorScreenPos(mn);
    ImGui::Dummy(ImVec2(w, 36.f));
    ImGui::EndGroup();
    return changed;
}

bool MultiSelect(const char* id, const char* label, std::vector<std::string>& picked,
                 const std::vector<Option>& items, const char* none, float width) {
    // one list is open at a time, so they can share the search box
    static std::string find;
    if (width > 0)
        Wrap(width);
    float w = width > 0 ? std::min(width, Room()) : Room();
    auto has = [&](const std::string& x) {
        return std::find(picked.begin(), picked.end(), x) != picked.end();
    };
    ImGui::BeginGroup();
    SmallLabel(label, w);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + w, mn.y + 36.f);
    bool hov = false, changed = false;
    std::string pop = std::string("##multi_") + id, sid = id;
    ImGui::PushID(id);
    bool opened = Hit("##multi", mn, mx, &hov);
    ImGui::PopID();
    if (opened) {
        find.clear();
        ImGui::OpenPopup(pop.c_str());
    }
    Mark(id, mn, mx);
    bool open = ImGui::IsPopupOpen(pop.c_str());
    dl->AddRectFilled(mn, mx, Fade(hov ? col::cardHi : col::card), Corner(8.f));
    dl->AddRect(mn, mx, Fade(open ? col::accent : (hov ? col::borderHi : col::border)), Corner(8.f), 0,
                open ? 1.6f : 1.f);
    std::string cur;
    for (const Option& o : items)
        if (has(o.id))
            cur += (cur.empty() ? "" : ", ") + o.name;
    if (picked.size() > 1)
        cur = std::to_string(picked.size()) + " picked: " + cur;
    Txt(dl, F.body, ImVec2(mn.x + 12.f, mn.y + 18.f - F.body->FontSize * .5f),
        Fade(cur.empty() ? col::textMute : col::text),
        Fit(F.body, cur.empty() ? std::string(none) : cur, w - 48.f).c_str());
    DrawIcon(dl, Icon::Chevron, ImVec2(mx.x - 20.f, mn.y + 18.f), 12.f, Fade(col::textDim), 1.6f);

    const float edge = 8.f, rowH = 34.f, screenH = ImGui::GetIO().DisplaySize.y;
    const bool search = items.size() > 10;
    float head = 34.f + (search ? 42.f : 0.f);
    float want = std::min(420.f, std::max<size_t>(1, items.size()) * rowH + head + 16.f);
    float below = screenH - edge - (mx.y + 4.f), above = mn.y - 4.f - edge;
    bool up = want > below && above > below;
    float ph = std::min(want, std::max(head + 60.f, up ? above : below));
    ImGui::SetNextWindowPos(ImVec2(mn.x, up ? mn.y - 4.f - ph : mx.y + 4.f));
    ImGui::SetNextWindowSize(ImVec2(w, ph));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.f, 6.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_Border, col::borderHi);
    if (ImGui::BeginPopup(pop.c_str(), ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        float fullW = ImGui::GetContentRegionAvail().x;
        if (search) {
            ImGui::SetNextItemWidth(fullW);
            ImGui::InputTextWithHint("##find", "Search...", find.data(), find.capacity() + 1,
                                     ImGuiInputTextFlags_CallbackResize, ResizeCb, &find);
            DebugPoints()[sid + ".find"] = Centre(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            ImGui::Dummy(ImVec2(1.f, 4.f));
        }
        std::vector<const Option*> shown;
        for (const Option& o : items)
            if (find.empty() || lower(o.name).find(lower(trim(find))) != std::string::npos)
                shown.push_back(&o);
        ImDrawList* pd = ImGui::GetWindowDrawList();
        ImVec2 h = ImGui::GetCursorScreenPos();
        auto link = [&](const char* text, const std::string& name, float x) {
            float tw = TextSz(F.small, text).x + 20.f;
            ImVec2 a(h.x + x, h.y), b(a.x + tw, a.y + 28.f);
            bool over = false, hit = Hit(name.c_str(), a, b, &over);
            Txt(pd, F.small, ImVec2(a.x + 10.f, a.y + 14.f - F.small->FontSize * .5f),
                Fade(over ? col::accentHi : col::textDim), text);
            DebugPoints()[name] = Centre(a, b);
            return hit;
        };
        if (link("Select all", sid + ".all", 0.f))
            for (const Option* o : shown)
                if (!has(o->id)) {
                    picked.push_back(o->id);
                    changed = true;
                }
        if (link("Clear", sid + ".none", 90.f) && !picked.empty()) {
            picked.clear();
            changed = true;
        }
        ImGui::SetCursorScreenPos(ImVec2(h.x, h.y + 30.f));
        ImGui::BeginChild("##rows", ImVec2(0.f, 0.f), false);
        pd = ImGui::GetWindowDrawList();
        float rowW = ImGui::GetContentRegionAvail().x;
        if (shown.empty()) {
            ImVec2 p = ImGui::GetCursorScreenPos();
            Txt(pd, F.body, ImVec2(p.x + 10.f, p.y + 6.f), Fade(col::textMute),
                items.empty() ? "Nothing to pick yet." : "Nothing with that name.");
            ImGui::Dummy(ImVec2(rowW, 28.f));
        }
        for (const Option* o : shown) {
            ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + rowW, a.y + rowH);
            float midY = a.y + rowH * .5f;
            bool over = false, on = has(o->id);
            ImGui::PushID(o->id.c_str());
            bool hit = Hit("##it", a, b, &over);
            ImGui::PopID();
            if (over)
                pd->AddRectFilled(a, b, Fade(col::accentDim), Corner(6.f));
            ImVec2 ta(a.x + 8.f, midY - 9.f), tb(a.x + 26.f, midY + 9.f);
            if (on) {
                pd->AddRectFilled(ta, tb, Fade(col::accent), Corner(5.f));
                DrawIcon(pd, Icon::Check, Centre(ta, tb), 12.f, Fade(TextOn(col::accent)), 2.f);
            } else
                pd->AddRect(ta, tb, Fade(col::borderHi), Corner(5.f), 0, 1.5f);
            float x = a.x + 38.f;
            if (o->colour) {
                pd->AddCircleFilled(ImVec2(x + 5.f, midY), 5.f, Fade(o->colour), 16);
                x += 18.f;
            }
            Txt(pd, F.body, ImVec2(x, midY - F.body->FontSize * .5f), Fade(on ? col::text : col::textDim),
                Fit(F.body, o->name, b.x - x - 8.f).c_str());
            // two roles may share a name
            if (!DebugPoints().count(sid + ":" + o->name))
                DebugPoints()[sid + ":" + o->name] = Centre(a, b);
            if (hit) {
                if (on)
                    picked.erase(std::remove(picked.begin(), picked.end(), o->id), picked.end());
                else
                    picked.push_back(o->id);
                changed = true;
            }
        }
        ImGui::EndChild();
        // Esc closes the list, not the dialog it may be in
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
            escUsed = ImGui::GetFrameCount();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    ImGui::SetCursorScreenPos(mn);
    ImGui::Dummy(ImVec2(w, 36.f));
    ImGui::EndGroup();
    return changed;
}

bool Seg(const char* id, int& index, const std::vector<std::string>& labels) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float total = 8.f, text = 0.f, pad = 28.f, n = (float)std::max<size_t>(1, labels.size());
    for (const auto& l : labels)
        text += TextSz(F.body, l.c_str()).x;
    // tighter when the row is wider than its card
    if (text + n * pad + 8.f > Avail())
        pad = std::max(8.f, (Avail() - 8.f - text) / n);
    std::vector<float> ws;
    for (const auto& l : labels) {
        ws.push_back(TextSz(F.body, l.c_str()).x + pad);
        total += ws.back();
    }
    Wrap(total);
    ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + total, mn.y + 38.f);
    dl->AddRectFilled(mn, mx, Fade(col::card), Corner(10.f));
    dl->AddRect(mn, mx, Fade(col::border), Corner(10.f), 0, 1.f);
    float x = mn.x + 4.f;
    bool changed = false;
    ImGui::PushID(id);
    for (size_t i = 0; i < labels.size(); i++) {
        ImVec2 a(x, mn.y + 4.f), b(x + ws[i], mx.y - 4.f);
        bool hov = false;
        ImGui::PushID((int)i);
        bool pick = Hit("##seg", a, b, &hov);
        ImGuiID gid = ImGui::GetItemID();
        ImGui::PopID();
        float s = Anim().Smooth(gid + 3, (int)i == index ? 1.f : 0.f, 16.f, (int)i == index ? 1.f : 0.f);
        if (s > 0.01f)
            dl->AddRectFilled(a, b, Fade(col::accentDim, s), Corner(7.f));
        else if (hov)
            dl->AddRectFilled(a, b, Fade(col::cardHi), Corner(7.f));
        TxtC(dl, F.body, a, b, Fade(Mix(col::textDim, col::text, std::max(s, hov ? .7f : 0.f))),
             labels[i].c_str());
        DebugPoints()[std::string(id) + "#" + std::to_string(i)] = Centre(a, b);
        DebugPoints()[std::string(id) + ":" + labels[i]] = Centre(a, b);
        if (pick && index != (int)i) {
            index = (int)i;
            changed = true;
        }
        x += ws[i];
    }
    ImGui::PopID();
    if (mx.x > L.left.back() + Avail() + 2.f)
        DebugPoints().cut.insert(id);
    ImGui::SetCursorScreenPos(mn);
    ImGui::Dummy(ImVec2(total, 38.f));
    return changed;
}

void Progress(float frac, float width) {
    float w = width > 0 ? width : Avail();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (frac < 0.f) {
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + 8.f), Fade(col::border), Corner(4.f));
        float t = (float)std::fmod(ImGui::GetTime() * 0.9, 1.0), a = p.x + (w + 80.f) * t - 80.f;
        dl->PushClipRect(p, ImVec2(p.x + w, p.y + 8.f), true);
        dl->AddRectFilled(ImVec2(a, p.y), ImVec2(a + 80.f, p.y + 8.f), Fade(col::accent), Corner(4.f));
        dl->PopClipRect();
    } else
        Bar(dl, p, ImVec2(p.x + w, p.y + 8.f), Clamp01(frac), col::accent, col::accentHi, 1.f);
    ImGui::Dummy(ImVec2(w, 12.f));
}

// Lists
ListResult List(const char* id, int count, float rowH, float height,
                const std::function<void(int, ImDrawList*, ImVec2, ImVec2, bool)>& draw, int selected,
                bool stickBottom) {
    ListResult out;
    float w = Avail();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImVec2 outer = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(outer, ImVec2(outer.x + w, outer.y + height), Fade(col::card),
                                              Corner(12.f));
    ImGui::GetWindowDrawList()->AddRect(outer, ImVec2(outer.x + w, outer.y + height), Fade(col::border),
                                        Corner(12.f), 0, 1.f);
    if (ImGui::BeginChild(id, ImVec2(w, height), false, ImGuiWindowFlags_NoBackground)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float rw = ImGui::GetContentRegionAvail().x;
        bool atEnd = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 30.f;
        float old = L.rowH;
        L.rowH = rowH;
        ImGuiListClipper clip;
        clip.Begin(count, rowH);
        while (clip.Step()) {
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
                ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + rw, mn.y + rowH);
                bool hov = false;
                ImGui::PushID(i);
                ImGui::SetNextItemAllowOverlap();
                bool clicked = Hit("##row", mn, mx, &hov);
                ImGui::PopID();
                if (clicked)
                    out.clicked = i;
                if (i == selected)
                    dl->AddRectFilled(mn, mx, Fade(col::accentDim, 0.55f));
                else if (hov)
                    dl->AddRectFilled(mn, mx, Fade(col::cardHi));
                DebugPoints()[std::string(id) + "#" + std::to_string(i)] = Centre(mn, mx);
                draw(i, dl, mn, mx, hov);
                ImGui::SetCursorScreenPos(ImVec2(mn.x, mx.y));
            }
        }
        clip.End();
        if (stickBottom && atEnd)
            ImGui::SetScrollY(ImGui::GetScrollMaxY());
        if (count == 0) {
            Txt(dl, F.body, ImVec2(outer.x + 16.f, outer.y + 14.f), Fade(col::textMute), "Nothing here yet.");
        }
        L.rowH = old;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    return out;
}

void Cell(ImDrawList* dl, ImVec2 rowMin, float x, float w, const std::string& s, ImU32 c, ImFont* f) {
    if (!f)
        f = F.body;
    std::string t = Fit(f, s, std::max(10.f, w));
    Txt(dl, f, ImVec2(rowMin.x + x, rowMin.y + L.rowH * .5f - f->FontSize * .5f), Fade(c), t.c_str());
}

// Dialogs
namespace {
Dialog g_dlg;
bool g_open = false, g_fresh = false, g_closeReq = false;
// how tall the contents and the whole dialog were in the last frame
float g_bodyH = 0.f, g_dlgH = 0.f;
}  // namespace

void OpenDialog(const Dialog& d) {
    g_dlg = d;
    g_open = true;
    g_fresh = true;
    g_closeReq = false;
}

void CloseDialog() {
    if (g_open)
        g_closeReq = true;
}

bool DialogOpen() {
    return g_open;
}

void Confirm(const std::string& title, const std::string& text, const std::string& yes, bool danger,
             std::function<void()> onYes) {
    Dialog d;
    d.title = title;
    d.ok = yes;
    d.danger = danger;
    d.body = [text] {
        Text(text, col::textDim);
    };
    d.onOk = [onYes] {
        if (onYes)
            onYes();
        return true;
    };
    OpenDialog(d);
}

void DrawDialog(ImVec2 display) {
    if (!g_open)
        return;
    const char* pid = "##vgdialog";
    if (g_fresh) {
        ImGui::OpenPopup(pid);
        g_fresh = false;
        g_bodyH = g_dlgH = 0.f;
    }
    // a little above the middle, but never past the edges of the window
    float midY = std::max(display.y * .42f, g_dlgH * .5f + 16.f);
    ImGui::SetNextWindowPos(ImVec2(display.x * .5f, midY), ImGuiCond_Always, ImVec2(.5f, .5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(g_dlg.width, display.x - 40.f), 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.f, 22.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Corner(14.f));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, col::cardHi);
    ImGui::PushStyleColor(ImGuiCol_Border, col::borderHi);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 0, 0, 170));
    bool vis = ImGui::BeginPopupModal(pid, nullptr,
                                      ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                          ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_AlwaysAutoResize);
    if (vis) {
        float inner = std::min(g_dlg.width, display.x - 40.f) - 48.f;
        L.stack.push_back(inner);
        L.left.push_back(ImGui::GetCursorScreenPos().x);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        Txt(dl, F.mid, ImGui::GetCursorScreenPos(), Fade(col::text), g_dlg.title.c_str());
        ImGui::Dummy(ImVec2(inner, F.mid->FontSize + 4.f));
        // contents that don't fit scroll; the title and the buttons always stay in view
        float room = std::max(120.f, display.y - 170.f);
        bool tall = g_bodyH > room;
        if (tall) {
            ImGui::BeginChild("##body", ImVec2(inner + 14.f, room), false, ImGuiWindowFlags_NoBackground);
            L.left.back() = ImGui::GetCursorScreenPos().x;
        }
        ImGui::BeginGroup();
        if (g_dlg.body)
            g_dlg.body();
        ImGui::EndGroup();
        g_bodyH = ImGui::GetItemRectSize().y;
        if (tall)
            ImGui::EndChild();
        ImGui::Dummy(ImVec2(1.f, 6.f));
        bool close = false;
        std::string okLabel = g_dlg.okText ? g_dlg.okText() : g_dlg.ok;
        float okW = TextSz(F.body, okLabel.c_str()).x + 48.f,
              caW = g_dlg.noCancel ? 0.f : TextSz(F.body, g_dlg.cancel.c_str()).x + 48.f;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                             std::max(0.f, inner - okW - caW - (g_dlg.noCancel ? 0.f : 10.f)));
        if (!g_dlg.noCancel) {
            if (Btn("dlg.cancel", g_dlg.cancel.c_str(), Icon::None, BtnStyle::Ghost))
                close = true;
            ImGui::SameLine(0.f, 10.f);
        }
        if (Btn("dlg.ok", okLabel.c_str(), g_dlg.danger ? Icon::Alert : Icon::None, BtnStyle::Primary)) {
            if (!g_dlg.onOk || g_dlg.onOk())
                close = true;
        }
        if (!g_dlg.noCancel && ImGui::IsKeyPressed(ImGuiKey_Escape) && escUsed != ImGui::GetFrameCount())
            close = true;
        L.stack.pop_back();
        L.left.pop_back();
        g_dlgH = ImGui::GetWindowHeight();
        if (g_closeReq) {
            close = true;
            g_closeReq = false;
        }
        if (close) {
            g_open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    } else if (!g_fresh) {
        g_open = false;
    }
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(3);
}

// Helpers
std::string When(double ts) {
    if (ts <= 0)
        return "-";
    std::string s = stampOf(ts);
    if (s.size() < 13)
        return "-";
    return s.substr(0, 4) + "-" + s.substr(4, 2) + "-" + s.substr(6, 2) + " " + s.substr(9, 2) + ":" +
           s.substr(11, 2);
}

std::string Ago(double ts) {
    return ts <= 0 ? std::string("never") : agoText(ts);
}

ImU32 LevelColour(const std::string& l) {
    return l == "ok" ? col::good : l == "warn" ? col::warn : l == "error" ? col::accent : col::textDim;
}

}  // namespace ui
}  // namespace vg
