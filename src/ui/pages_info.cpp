// The Info page: what Vanguard is, what it can do, what is new, and who made it.
#include "pagekit.h"
#include "logo.h"
#include "pages.h"
#include "whatsnew.h"

namespace vg {
namespace {

struct Point {
    const char* title;
    const char* text;
};

const Point kDoes[] = {
    {"Moderation", "Warn, time out, kick, ban, notes, cases with reasons, purge, slowmode and lockdown."},
    {"Slash commands", "65 commands, Mod Buttons, right-click actions and a private !help for your staff."},
    {"Staff Levels",
     "New staff get the harmless commands. Kick, ban and the rest are for the people you trust."},
    {"Anti-Nuke", "A rogue admin loses their roles, and deleted channels, roles and messages are put back."},
    {"Anti-Raid and Auto Moderation",
     "Stops join raids, spam, bad words, links and invites by your own rules."},
    {"Event Log and message archive", "See what was edited or deleted, and by whom."},
    {"For your members", "Tickets, reports, suggestions, verification, self roles, auto replies and tags."},
    {"Music", "Your own songs and internet radio in voice channels, with a queue and /play."},
    {"Fun", "Levels with rewards, giveaways, polls, and voice rooms that open by themselves."},
    {"Automatic helpers", "Scheduled and sticky messages, channel clean-up, name filter and a watchlist."},
    {"Streamer Mode",
     "One press posts that you are live, and your links look good. Private things can be hidden."},
    {"Restore", "Copy a whole server to a new one, keep saved copies, and bring verified members back."},
    {"Your bot", "Several bots, bot profile, status and Rich Presence, insights and a live chat."},
};

const Point kEarlier[] = {
    {"Anti-Nuke rebuilds",
     "Channels, categories, roles and messages come back after a grief. /rebuild does it by hand."},
    {"Staff Levels and !help", "Four levels for your staff roles, and a command list only they can see."},
    {"Your account",
     "Connect your Discord to see your name and picture at the top right. Google comes later."},
    {"More looks",
     "18 colour themes, three shapes (classic, round, square), and the top bar follows the theme."},
    {"New logo", "A V instead of the old shield. The window's icon takes the colour of your theme."},
    {"Bot profile", "A live preview, banner, tags, the status dot, and a different look per server."},
    {"From 12.1", "Streamer Mode, and lists that scroll all the way to your last channel."},
};

const Point kNot[] = {
    {"YouTube and Spotify", "They don't allow bots to play their music. Your own files and radio work."},
    {"Threads, forum posts, pins and reactions",
     "Discord gives bots no way to bring these back after a grief."},
    {"Protection from the owner", "Nobody can take roles from the owner of a server, not even a bot."},
    {"24/7 hosting", "The bot is online while Vanguard is open on your PC."},
    {"Mac, Linux, phone or web", "Vanguard is a Windows program."},
    {"AI", "Vanguard follows the rules you set. None of your messages go to an AI."},
};

template <size_t N>
void Points(const char* id, const char* title, const char* sub, Icon ic, ImU32 tone, const Point (&list)[N]) {
    if (ui::CardBegin(id, title, sub)) {
        for (const Point& p : list) {
            ImVec2 o = ImGui::GetCursorScreenPos();
            DrawIcon(ImGui::GetWindowDrawList(), ic, ImVec2(o.x + 9.f, o.y + 10.f), 14.f, Fade(tone), 1.8f);
            ImGui::Indent(30.f);
            float w = ui::Avail() - 30.f;
            ui::Text(p.title, col::text, nullptr, w);
            ui::Nudge(-6.f);
            ui::Text(p.text, col::textDim, F.small, w);
            ImGui::Unindent(30.f);
            ui::Gap(4.f);
        }
    }
    ui::CardEnd();
}

struct Info : PageBase {
    void Draw(App& a) override {
        ui::Title("Info", "Everything about Vanguard on one page.");
        if (ui::CardBegin("in.about")) {
            ImVec2 o = ImGui::GetCursorScreenPos();
            DrawLogo(ImGui::GetWindowDrawList(), ImVec2(o.x + 44.f, o.y + 48.f), 74.f);
            ImGui::Indent(108.f);
            float w = ui::Avail() - 108.f;
            ui::Text("Vanguard", col::text, F.title, w);
            ui::Nudge(-4.f);
            ui::Text("Version " + a.St()["version"].asStr(), col::accentHi, nullptr, w);
            ui::Text(
                "A Discord bot control panel for moderating, protecting and restoring your servers. It runs "
                "on your own PC, with your own bot.",
                col::textDim, nullptr, w);
            ImGui::Unindent(108.f);
            ui::Rule();
            Creator(a);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        WhatsNew(a);
        ui::Gap(14.f);
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        Points("in.does", "What it can do", nullptr, Icon::Check, col::good, kDoes);
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        Points("in.earlier", "Added earlier in 12", nullptr, Icon::Plus, col::accentHi, kEarlier);
        ui::Gap(14.f);
        Points("in.not", "What it doesn't have", "So nobody buys it for the wrong reason.", Icon::Close,
               col::textMute, kNot);
        ui::ColumnEnd();
    }

    void WhatsNew(App& a) {
        std::string title = std::string("New in version ") + kNewVersion;
        if (ui::CardBegin("in.new", title.c_str())) {
            bool first = true;
            for (const NewThing& n : kNewThings) {
                if (!first)
                    ui::Rule();
                first = false;
                if (n.page != Page::Count) {
                    if (ui::Btn((std::string("in.open.") + PageKey(n.page)).c_str(), "Open", Icon::Arrow,
                                n.badge ? BtnStyle::Primary : BtnStyle::Ghost, true, 104.f))
                        a.GoTo(n.page);
                    ImGui::SameLine(0.f, 16.f);
                }
                ImGui::BeginGroup();
                float w = ui::Room();
                ui::Text(n.title, col::text, nullptr, w);
                ui::Nudge(-6.f);
                ui::Text(n.text, col::textDim, F.small, w);
                ImGui::EndGroup();
            }
        }
        ui::CardEnd();
    }

    void Creator(App& a) {
        const std::string link = "https://github.com/bemwee";
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        const char* by = "Created by ";
        const char* who = "bemweee";
        const char* shown = "{github.com/bemwee}";
        float x = p.x, y = p.y + 4.f;
        Txt(dl, F.mid, ImVec2(x, y), Fade(col::textDim), by);
        x += TextSz(F.mid, by).x;
        Txt(dl, F.mid, ImVec2(x, y), Fade(col::text), who);
        x += TextSz(F.mid, who).x + 10.f;
        ImVec2 ts = TextSz(F.mid, shown), mn(x, y), mx(x + ts.x, y + ts.y);
        DebugPoints()["in.creator"] = ImVec2((mn.x + mx.x) * .5f, (mn.y + mx.y) * .5f);
        bool hov = false;
        if (Hit("##creator", mn, mx, &hov))
            a.Do("app.openUrl", jobj({{"url", link}}));
        if (hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            dl->AddLine(ImVec2(mn.x, mx.y + 1.f), ImVec2(mx.x, mx.y + 1.f), Fade(col::accentHi), 1.f);
        }
        Txt(dl, F.mid, mn, Fade(col::accentHi), shown);
        ImGui::SetCursorScreenPos(ImVec2(p.x, mx.y));
        ui::Gap(8.f);
        const std::string repo = link + "/Vanguard";
        if (ui::Btn("in.github", "Vanguard on GitHub", Icon::Arrow, BtnStyle::Ghost))
            a.Do("app.openUrl", jobj({{"url", repo}}));
        ImGui::SameLine(0.f, 8.f);
        if (ui::Btn("in.privacy", "Privacy policy", Icon::Arrow, BtnStyle::Ghost))
            a.Do("app.openUrl", jobj({{"url", repo + "/blob/main/PRIVACY.md"}}));
        ImGui::SameLine(0.f, 8.f);
        if (ui::Btn("in.terms", "Terms of use", Icon::Arrow, BtnStyle::Ghost))
            a.Do("app.openUrl", jobj({{"url", repo + "/blob/main/TERMS.md"}}));
    }
};
}  // namespace

std::unique_ptr<PageBase> MakeInfoPage(Page p) {
    return p == Page::Info ? std::make_unique<Info>() : nullptr;
}

}  // namespace vg
