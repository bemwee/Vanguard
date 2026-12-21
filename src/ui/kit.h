// kit.h - the page toolkit: headings, cards, buttons, inputs, lists, dialogs. Every page is a few lines of these.
// Everything draws with the crimson look from widgets.h and registers itself under an id, so the headless tests can find and click it.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "../core/json.h"
#include "widgets.h"

namespace vg {
namespace ui {

// ---------- the frame
void BeginFrame(float contentWidth);            // once per frame, before the page draws
float Avail();                                  // width the next thing may use (inside a card: the card's inner width)
float Room();                                   // like Avail() but only what is left of the row (after a SameLine)

// ---------- text
void Title(const char* title, const char* sub = nullptr);
void H2(const char* t);                         // small heading inside a card
void Text(const std::string& t, ImU32 c = col::text, ImFont* f = nullptr, float wrap = 0);   // wrapped paragraph
void Note(const std::string& t, ImU32 c = col::textDim);                                     // small grey wrapped paragraph
void Mono(const std::string& t, ImU32 c = col::textDim);                                     // one line, cut to fit (ids, paths)
void Gap(float px = 10.f);
void Nudge(float px);                           // move the next thing down by exactly px (unlike Gap, no extra item spacing)
void Rule();                                    // thin separator line
void Tag(const std::string& text, ImU32 colour, const char* id = nullptr);                   // small inline pill (SameLine-able)
void Callout(const std::string& text, int kind /*0 info 1 warn 2 bad 3 good*/);              // a coloured notice box

// ---------- structure
/// a card; width 0 = the full row. Returns true (always) so it can be used as if (CardBegin(..)) { ... CardEnd(); } - but CardEnd() is ALWAYS needed.
bool CardBegin(const char* id, const char* title = nullptr, const char* sub = nullptr, float width = 0.f);
void CardEnd();
std::vector<float> Columns(int n, float gap = 16.f);     // equal widths that fill Avail()
/// one column of a row of columns:  ColumnBegin(w[0]); ...; ColumnEnd(); ImGui::SameLine(0, gap); ColumnBegin(w[1]); ...
void ColumnBegin(float width);
void ColumnEnd();
float FillHeight(float reserveBelow, float minHeight = 200.f);   // height left in the page from here down (for lists)

// ---------- controls (all return true when pressed / changed)
bool Btn(const char* id, const char* label, Icon ic = Icon::None, BtnStyle st = BtnStyle::Primary, bool enabled = true, float width = 0.f);
bool Switch(const char* id, const char* label, bool* v, const char* hint = nullptr);
bool Check(const char* id, const char* label, bool* v);
bool Input(const char* id, const char* label, std::string& v, const char* placeholder = "", float width = 0.f, bool secret = false, bool enterReturns = false);
bool InputMulti(const char* id, const char* label, std::string& v, float height = 120.f, float width = 0.f);
bool Num(const char* id, const char* label, double& v, double lo, double hi, float width = 110.f);
bool Select(const char* id, const char* label, int& index, const std::vector<std::string>& items, float width = 0.f);
/// a row of tabs / filter chips. Registers "id#i" and "id:label". Returns true when another one was picked.
bool Seg(const char* id, int& index, const std::vector<std::string>& labels);
/// a thin progress bar (frac 0..1, or < 0 for "working, unknown")
void Progress(float frac, float width = 0.f);

// ---------- a scrolling list of equal rows (draws only what is visible). draw(i, dl, min, max, hovered) paints one row.
struct ListResult { int clicked = -1; };
ListResult List(const char* id, int count, float rowHeight, float height, const std::function<void(int, ImDrawList*, ImVec2, ImVec2, bool)>& draw, int selected = -1, bool stickBottom = false);
/// text columns for a row: positions as fractions of the width
void Cell(ImDrawList* dl, ImVec2 rowMin, float x, float w, const std::string& s, ImU32 c = col::text, ImFont* f = nullptr);

// ---------- dialogs (one at a time, on top of everything)
struct Dialog {
    std::string title, ok = "OK", cancel = "Cancel"; bool danger = false, noCancel = false; float width = 480.f;
    std::function<void()> body;                  // draws the contents (inputs etc.)
    std::function<bool()> onOk;                  // true = close
    std::function<std::string()> okText;         // optional: the main button's text, asked every frame
};
void OpenDialog(const Dialog& d);
void Confirm(const std::string& title, const std::string& text, const std::string& yes, bool danger, std::function<void()> onYes);
void DrawDialog(ImVec2 display);                 // call last, once per frame
bool DialogOpen();
void CloseDialog();                              // from outside (after something started in onOk has finished)

// ---------- helpers
std::string When(double ts);                     // 2026-01-31 23:59
std::string Ago(double ts);
ImU32 LevelColour(const std::string& level);

}  // namespace ui
}  // namespace vg
