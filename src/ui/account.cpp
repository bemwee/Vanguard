#include "account.h"
#include <map>
#include "../core/util.h"
#include "pagekit.h"

namespace vg {

std::function<ImTextureID(const unsigned char* pixels, int size)> MakeTexture;

namespace {
const char* kPrivacy = "https://github.com/bemwee/Vanguard/blob/main/PRIVACY.md";

struct Picture {
    ImTextureID tex = 0;
    std::string key;
};

std::map<std::string, Picture>& Pictures() {
    static std::map<std::string, Picture> p;
    return p;
}

ImTextureID PictureOf(App& a, const std::string& who, const Json& person) {
    std::string file = person["picture"].asStr();
    if (file.empty() || !MakeTexture || !a.C().platform().decodeImage)
        return 0;
    Picture& p = Pictures()[who];
    std::string key = person["id"].asStr() + "|" + std::to_string(person["at"].asInt());
    if (p.key == key)
        return p.tex;
    p.key = key;
    p.tex = 0;
    const int size = 128;
    std::string bytes, pixels;
    if (readFile(pathJoin(a.C().home(), file), bytes) && a.C().platform().decodeImage(bytes, size, pixels) &&
        pixels.size() == (size_t)size * size * 4)
        p.tex = MakeTexture((const unsigned char*)pixels.data(), size);
    return p.tex;
}

void Face(App& a, ImDrawList* dl, const std::string& who, const Json& person, ImVec2 c, float r) {
    ImTextureID tex = PictureOf(a, who, person);
    if (!tex) {
        // the first letter, also when it is more than one byte long
        std::string n = person["name"].asStr();
        size_t len = 1;
        while (len < n.size() && ((unsigned char)n[len] & 0xC0) == 0x80)
            len++;
        Avatar(dl, c, r, Fade(col::accentDim), n.substr(0, len).c_str());
        return;
    }
    float corner = Corner(1.f) > 0.f ? r : 4.f;
    dl->AddImageRounded(tex, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), ImVec2(0, 0), ImVec2(1, 1),
                        Fade(IM_COL32_WHITE), corner);
}

// Google's G in its own four colours (their rules ask for exactly this)
void GoogleG(ImDrawList* dl, ImVec2 c, float size) {
    const float r = size * .39f, th = size * .2f, deg = 3.14159265f / 180.f;
    auto arc = [&](float from, float to, ImU32 col) {
        dl->PathArcTo(c, r, from * deg, to * deg, 20);
        dl->PathStroke(Fade(col), 0, th);
    };
    arc(-1.f, 47.f, IM_COL32(66, 133, 244, 255));
    arc(46.f, 152.f, IM_COL32(52, 168, 83, 255));
    arc(151.f, 207.f, IM_COL32(251, 188, 5, 255));
    arc(206.f, 318.f, IM_COL32(234, 67, 53, 255));
    dl->AddRectFilled(ImVec2(c.x, c.y - th * .5f), ImVec2(c.x + r + th * .5f, c.y + th * .5f),
                      Fade(IM_COL32(66, 133, 244, 255)));
}

bool SignInButton(const std::string& who, bool enabled) {
    const bool google = who == "google";
    ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + ui::Avail(), mn.y + 44.f);
    std::string id = "acc.in." + who;
    DebugPoints()[id] = ImVec2((mn.x + mx.x) * .5f, (mn.y + mx.y) * .5f);
    bool hov = false;
    ImGui::PushID(id.c_str());
    bool clicked = Hit("##in", mn, mx, &hov);
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float alpha = enabled ? 1.f : 0.4f;
    ImU32 fill = google ? IM_COL32(255, 255, 255, 255) : IM_COL32(88, 101, 242, 255);
    if (hov && enabled)
        fill = Mix(fill, google ? IM_COL32(200, 205, 215, 255) : IM_COL32(255, 255, 255, 255), 0.18f);
    ImU32 text = google ? IM_COL32(31, 31, 31, 255) : IM_COL32(255, 255, 255, 255);
    dl->AddRectFilled(mn, mx, Fade(fill, alpha), Corner(10.f));
    std::string label = google ? "Continue with Google" : "Continue with Discord";
    ImVec2 ts = TextSz(F.body, label.c_str());
    float x = (mn.x + mx.x - ts.x - 30.f) * .5f, y = (mn.y + mx.y) * .5f;
    if (google)
        GoogleG(dl, ImVec2(x + 9.f, y), 19.f);
    else
        DrawIcon(dl, Icon::Chat, ImVec2(x + 9.f, y), 18.f, Fade(text, alpha), 1.8f);
    Txt(dl, F.body, ImVec2(x + 30.f, y - ts.y * .5f), Fade(text, alpha), label.c_str());
    if (!enabled)
        ui::Note("Not set up in this copy of Vanguard yet.", col::textMute);
    return clicked && enabled;
}

void AccountBody(App& a, bool first) {
    const Json& acc = a.St()["account"];
    std::string waiting = acc["waiting"].asStr();
    if (!waiting.empty()) {
        ui::Text(std::string("Finish the login in your browser. ") +
                     (waiting == "google" ? "Google" : "Discord") + " asks you there, and I wait here.",
                 col::textDim);
        ui::Progress(-1.f);
        ui::Gap(6.f);
        if (ui::Btn("acc.stop", "Stop waiting", Icon::Close, BtnStyle::Ghost))
            a.Do("account.cancel");
        return;
    }
    ui::Text(first
                 ? "Do you want to connect your account? Your name and picture then show at the top. You can "
                   "also skip this: everything in Vanguard works without it."
                 : "Your name and picture at the top of Vanguard. Everything also works without it.",
             col::textDim);
    ui::Gap(4.f);
    for (const char* who : {"discord", "google"}) {
        const Json& p = acc[who];
        if (!p.isObj()) {
            if (SignInButton(who, acc["can"][who].asBool()))
                a.Do("account.signIn", jobj({{"with", who}}));
            continue;
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 o = ImGui::GetCursorScreenPos();
        float w = ui::Avail();
        Face(a, dl, who, p, ImVec2(o.x + 22.f, o.y + 22.f), 20.f);
        Txt(dl, F.body, ImVec2(o.x + 54.f, o.y + 4.f), Fade(col::text),
            Fit(F.body, p["name"].asStr(), w - 190.f).c_str());
        std::string sub = who == std::string("google") ? "Google" : "Discord  -  @" + p["handle"].asStr();
        Txt(dl, F.small, ImVec2(o.x + 54.f, o.y + 25.f), Fade(col::textMute),
            Fit(F.small, sub, w - 190.f).c_str());
        ImGui::SetCursorScreenPos(ImVec2(o.x + w - 112.f, o.y + 2.f));
        if (ui::Btn((std::string("acc.out.") + who).c_str(), "Sign out", Icon::None, BtnStyle::Ghost, true,
                    112.f))
            a.Do("account.signOut", jobj({{"with", who}}), nullptr, "Signed out.");
    }
    if (!acc["error"].asStr().empty())
        ui::Callout(acc["error"].asStr(), 1);
    ui::Note(
        "The login happens in your browser, so Vanguard never sees your password. It only reads your name "
        "and picture and keeps them on this PC.",
        col::textMute);
    if (ui::Btn("acc.privacy", "Privacy policy", Icon::Arrow, BtnStyle::Ghost))
        a.Do("app.openUrl", jobj({{"url", kPrivacy}}));
    if (first) {
        ui::Gap(4.f);
        pg::CfgSwitch(a, "acc.ask", "Ask me when Vanguard starts", "options.ask_signin", true);
    }
}
}  // namespace

void ForgetPictures() {
    Pictures().clear();
}

void OpenAccount(App& a, bool first) {
    App* ap = &a;
    ui::Dialog d;
    d.title = first ? "Welcome to Vanguard" : "Your account";
    d.noCancel = true;
    d.width = 460.f;
    // once somebody is signed in there is nothing left to skip
    d.okText = [ap, first]() -> std::string {
        const Json& acc = ap->St()["account"];
        return first && !acc["discord"].isObj() && !acc["google"].isObj() ? "Not now" : "Done";
    };
    d.body = [ap, first] {
        AccountBody(*ap, first);
    };
    d.onOk = [ap] {
        if (!ap->St()["account"]["waiting"].asStr().empty())
            ap->Do("account.cancel");
        return true;
    };
    ui::OpenDialog(d);
}

void DrawAccount(App& a, float contentW) {
    const Json& acc = a.St()["account"];
    const std::string who = acc["discord"].isObj() ? "discord" : "google";
    const Json& p = acc[who];
    std::string name = p.isObj() ? Fit(F.body, p["name"].asStr(), 150.f) : "Sign in";
    float w = TextSz(F.body, name.c_str()).x + 58.f, h = 40.f;
    ImVec2 back = ImGui::GetCursorScreenPos();
    ImVec2 mn(back.x + contentW - w, back.y - 2.f), mx(back.x + contentW, mn.y + h);
    DebugPoints()["acc.chip"] = ImVec2((mn.x + mx.x) * .5f, (mn.y + mx.y) * .5f);
    bool hov = false;
    ImGui::PushID("acc.chip");
    bool clicked = Hit("##chip", mn, mx, &hov);
    ImGuiID id = ImGui::GetItemID();
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float k = Anim().Smooth(id, hov ? 1.f : 0.f, 14.f);
    Pill(dl, mn, mx, Fade(Mix(col::card, col::cardHi, k)), Fade(Mix(col::border, col::accent, k)));
    ImVec2 c(mn.x + 21.f, (mn.y + mx.y) * .5f);
    if (p.isObj())
        Face(a, dl, who, p, c, 15.f);
    else
        DrawIcon(dl, Icon::User, c, 18.f, Fade(col::accentHi), 1.7f);
    Txt(dl, F.body, ImVec2(mn.x + 43.f, c.y - F.body->FontSize * .5f), Fade(Mix(col::textDim, col::text, k)),
        name.c_str());
    ImGui::SetCursorScreenPos(back);
    if (clicked)
        OpenAccount(a, false);
}

}  // namespace vg
