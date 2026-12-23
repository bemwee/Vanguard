// kit.h - the page toolkit: headings, cards, buttons, inputs, lists, dialogs. Every page is a few lines of
// these. Everything draws with the crimson look from widgets.h and registers itself under an id, so the
// headless tests can find and click it.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "../core/json.h"
#include "widgets.h"

namespace vg {
namespace ui {

// The frame
// once per frame, before the page draws
void BeginFrame(float contentWidth);
// width the next thing may use (inside a card: the card's inner width)
float Avail();
// like Avail() but only what is left of the row (after a SameLine)
float Room();
// after SameLine(): starts a new line when something w wide would stick out of the card. Buttons, switches
// and fields do this by themselves.
void Wrap(float w);

// Text
void Title(const char* title, const char* sub = nullptr);
// small heading inside a card
void H2(const char* t);
// wrapped paragraph
void Text(const std::string& t, ImU32 c = col::text, ImFont* f = nullptr, float wrap = 0);
// small grey wrapped paragraph
void Note(const std::string& t, ImU32 c = col::textDim);
// one line, cut to fit (ids, paths)
void Mono(const std::string& t, ImU32 c = col::textDim);
// "Hide private things while I stream": keys, IDs and folders are not drawn (Mono() does this by itself)
void SetHidden(bool on);
bool Hidden();
std::string Private(const std::string& s);
void Gap(float px = 10.f);
// move the next thing down by exactly px (unlike Gap, no extra item spacing)
void Nudge(float px);
// thin separator line
void Rule();
// small inline pill (SameLine-able)
void Tag(const std::string& text, ImU32 colour, const char* id = nullptr);
// a coloured notice box
void Callout(const std::string& text, int kind /*0 info 1 warn 2 bad 3 good*/);

// Structure
/// a card; width 0 = the full row. Returns true (always) so it can be used as if (CardBegin(..)) { ...
/// CardEnd(); } - but CardEnd() is ALWAYS needed.
bool CardBegin(const char* id, const char* title = nullptr, const char* sub = nullptr, float width = 0.f);
void CardEnd();
// equal widths that fill Avail()
std::vector<float> Columns(int n, float gap = 16.f);
/// one column of a row of columns:  ColumnBegin(w[0]); ...; ColumnEnd(); ImGui::SameLine(0, gap);
/// ColumnBegin(w[1]); ...
void ColumnBegin(float width);
void ColumnEnd();
// height left in the page from here down (for lists)
float FillHeight(float reserveBelow, float minHeight = 200.f);

// Controls (all return true when pressed / changed)
bool Btn(const char* id, const char* label, Icon ic = Icon::None, BtnStyle st = BtnStyle::Primary,
         bool enabled = true, float width = 0.f);
bool Switch(const char* id, const char* label, bool* v, const char* hint = nullptr);
bool Check(const char* id, const char* label, bool* v);
bool Input(const char* id, const char* label, std::string& v, const char* placeholder = "", float width = 0.f,
           bool secret = false, bool enterReturns = false);
bool InputMulti(const char* id, const char* label, std::string& v, float height = 120.f, float width = 0.f);
bool Num(const char* id, const char* label, double& v, double lo, double hi, float width = 110.f);
bool Select(const char* id, const char* label, int& index, const std::vector<std::string>& items,
            float width = 0.f);

struct Option {
    std::string id, name;
    // the dot in front of it
    ImU32 colour = 0;
};

/// a list you tick as many things in as you like; it stays open until you click somewhere else.
/// `picked` holds the ids. Registers "id:name", "id.all", "id.none" and "id.find".
bool MultiSelect(const char* id, const char* label, std::vector<std::string>& picked,
                 const std::vector<Option>& items, const char* none = "Click to pick...", float width = 0.f);
/// a row of tabs / filter chips. Registers "id#i" and "id:label". Returns true when another one was picked.
bool Seg(const char* id, int& index, const std::vector<std::string>& labels);
/// a thin progress bar (frac 0..1, or < 0 for "working, unknown")
void Progress(float frac, float width = 0.f);

// A scrolling list of equal rows (draws only what is visible). draw(i, dl, min, max, hovered) paints one row.
struct ListResult {
    int clicked = -1;
};

ListResult List(const char* id, int count, float rowHeight, float height,
                const std::function<void(int, ImDrawList*, ImVec2, ImVec2, bool)>& draw, int selected = -1,
                bool stickBottom = false);
/// text columns for a row: positions as fractions of the width
void Cell(ImDrawList* dl, ImVec2 rowMin, float x, float w, const std::string& s, ImU32 c = col::text,
          ImFont* f = nullptr);

// Dialogs (one at a time, on top of everything)
struct Dialog {
    std::string title, ok = "OK", cancel = "Cancel";
    bool danger = false, noCancel = false;
    float width = 480.f;
    // draws the contents (inputs etc.)
    std::function<void()> body;
    // true = close
    std::function<bool()> onOk;
    // optional: the main button's text, asked every frame
    std::function<std::string()> okText;
};

void OpenDialog(const Dialog& d);
void Confirm(const std::string& title, const std::string& text, const std::string& yes, bool danger,
             std::function<void()> onYes);
// call last, once per frame
void DrawDialog(ImVec2 display);
bool DialogOpen();
// from outside (after something started in onOk has finished)
void CloseDialog();

// Helpers
// 2026-01-31 23:59
std::string When(double ts);
std::string Ago(double ts);
ImU32 LevelColour(const std::string& level);

}  // namespace ui
}  // namespace vg
