// pages_fun.cpp - Music, Levels, Giveaways & Polls, Voice Rooms
#include "modulepage.h"

namespace vg {
namespace {
using namespace pg;

/// a picker over (id, name) pairs; keeps what was picked when the list changes
void Pick(const char* id, const char* label, const Choices& items, std::string& value, float width = 0.f) {
    std::vector<std::string> names;
    int at = 0;
    for (size_t i = 0; i < items.size(); i++) {
        names.push_back(items[i].second);
        if (items[i].first == value)
            at = (int)i;
    }
    if (ui::Select(id, label, at, names, width))
        value = items[(size_t)at].first;
}

std::string Length(double sec) {
    long long s = (long long)std::max(0.0, sec);
    char b[32];
    if (s >= 3600)
        std::snprintf(b, sizeof b, "%lld:%02lld:%02lld", s / 3600, s / 60 % 60, s % 60);
    else
        std::snprintf(b, sizeof b, "%lld:%02lld", s / 60, s % 60);
    return b;
}

// Music
struct MusicPage : ModulePage {
    Fetch state, lib;
    int rev = 0, libRev = 0;
    std::string channel, search, stationName, stationUrl;
    // the slider while somebody is dragging it
    double volume = -1;
    std::string volumeOf;

    MusicPage()
        : ModulePage("Music", "Play your own songs and internet radio in a voice channel.", {"music"}) {}

    void Show(App& a) override {
        ModulePage::Show(a);
        state.Reset();
        lib.Reset();
        volume = -1;
    }

    void Do(App& a, const char* what, const Json& value = Json()) {
        a.Do("musicDo", jobj({{"gid", a.Gid()}, {"what", what}, {"value", value}}),
             [this](const Json&) { rev++; });
    }

    void Player(App& a, const std::string& gid) {
        state.Ensure(a, "music", jobj({{"gid", gid}}),
                     gid + "|" + std::to_string(rev) + "|" + std::to_string((long long)ImGui::GetTime()));
        const Json& s = state.data();
        const Json& now = s["now"];
        // between two songs there is a moment without one
        bool playing = now.isObj() || s["waiting"].asInt() > 0, paused = s["paused"].asBool();
        if (ui::CardBegin("mu.player", "Player")) {
            Choices c{{"", "Pick a voice channel..."}};
            for (const Json& x : info.data()["voice"].arr())
                if (!x["stage"].asBool())
                    c.push_back({x["id"].asStr(), x["name"].asStr()});
            // it may have been called to another channel from Discord
            if (channel.empty())
                channel = s["channel"].asStr();
            Pick("mu.channel", "Voice channel", c, channel);
            ui::Gap(10.f);
            if (!playing)
                ui::Text("Nothing is playing. Pick a voice channel and a song, then press Play.",
                         col::textMute);
            else if (!now.isObj())
                ui::Text("One moment...", col::textMute);
            else {
                ui::H2(now["title"].asStr().c_str());
                std::string line = now["song"].asStr();
                if (line.empty())
                    line = now["radio"].asBool() ? "Radio" : "";
                double len = now["length"].asNum(), at = now["at"].asNum();
                if (!now["radio"].asBool())
                    line = Length(at) + (len > 0 ? " / " + Length(len) : "");
                if (!now["by"].asStr().empty())
                    line += "   picked by " + now["by"].asStr();
                ui::Note(line);
                if (len > 0)
                    ui::Progress((float)std::min(1.0, at / len));
            }
            if (!s["note"].asStr().empty())
                ui::Callout(s["note"].asStr(), 1);
            else if (playing && !s["connected"].asBool())
                ui::Note("Connecting to the voice channel...");
            else if (playing && s["alone"].asBool())
                ui::Note("Waiting: nobody is listening.");
            ui::Gap(8.f);
            if (ui::Btn("mu.toggle", paused ? "Play" : "Pause", paused ? Icon::Play : Icon::Pause,
                        BtnStyle::Primary, playing))
                Do(a, paused ? "resume" : "pause");
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("mu.skip", "Skip", Icon::Skip, BtnStyle::Ghost, playing))
                Do(a, "skip");
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("mu.stop", "Stop", Icon::Square, BtnStyle::Ghost, playing))
                Do(a, "stop");
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("mu.leave", "Leave", Icon::Close, BtnStyle::Ghost, !s["channel"].asStr().empty())) {
                channel.clear();
                Do(a, "leave");
            }
            ui::Gap(8.f);
            Controls(a, gid, s);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        Queue(a, s);
    }

    void Controls(App& a, const std::string& gid, const Json& s) {
        if (volume < 0 || volumeOf != gid) {
            if (!s.isObj())
                return;
            volume = s["volume"].asNum();
            volumeOf = gid;
        }
        ui::Num("mu.volume", "Volume (0-200)", volume, 0, 200, 130.f);
        ImGui::SameLine(0.f, 10.f);
        ImGui::BeginGroup();
        ui::Nudge(18.f);
        if (ui::Btn("mu.volume.set", "Set", Icon::Check, BtnStyle::Ghost))
            Do(a, "volume", (long long)volume);
        ImGui::EndGroup();
        static const Choices loops = {{"off", "Off"}, {"song", "This song"}, {"queue", "The queue"}};
        std::vector<std::string> names;
        for (const auto& l : loops)
            names.push_back(l.second);
        int at = std::max(0, IndexOf(loops, s["loop"].asStr()));
        ui::Gap(6.f);
        ui::Note("Repeat");
        if (ui::Seg("mu.loop", at, names))
            Do(a, "loop", loops[(size_t)at].first);
    }

    void Queue(App& a, const Json& s) {
        const Json& q = s["queue"];
        long long waiting = s["waiting"].asInt();
        if (ui::CardBegin("mu.queue", "Up next", waiting ? Plural(waiting, "song").c_str() : nullptr)) {
            if (!q.size())
                ui::Text("The queue is empty.", col::textMute);
            for (size_t i = 0; i < q.size() && i < 12; i++) {
                std::string id = "mu.q" + std::to_string(i);
                if (ui::Btn((id + ".del").c_str(), "Remove", Icon::Close, BtnStyle::Ghost))
                    Do(a, "remove", i);
                ImGui::SameLine(0.f, 8.f);
                if (ui::Btn((id + ".first").c_str(), "Next", Icon::Arrow, BtnStyle::Ghost, i > 0))
                    Do(a, "first", i);
                ImGui::SameLine(0.f, 12.f);
                ImGui::BeginGroup();
                ui::Nudge(8.f);
                ui::Text(q.at(i)["title"].asStr());
                ImGui::EndGroup();
            }
            if (waiting > 12)
                ui::Note("and " + Plural(waiting - 12, "more song"));
            if (q.size()) {
                ui::Gap(8.f);
                if (ui::Btn("mu.shuffle", "Mix", Icon::Restore, BtnStyle::Ghost))
                    Do(a, "shuffle");
                ImGui::SameLine(0.f, 8.f);
                if (ui::Btn("mu.clear", "Empty the queue", Icon::Close, BtnStyle::Ghost))
                    Do(a, "clear");
            }
        }
        ui::CardEnd();
    }

    void PlayRow(App& a, const Json& row, bool next) {
        if (channel.empty()) {
            Toast("Pick a voice channel first.", false);
            return;
        }
        a.Do("musicPlay",
             jobj({{"gid", a.Gid()}, {"channelId", channel}, {"id", row["id"].asStr()}, {"next", next}}),
             [this](const Json&) { rev++; });
    }

    void Library(App& a) {
        lib.Ensure(a, "musicLibrary", jobj({{"search", search}}), std::to_string(libRev) + "|" + search);
        const Json& l = lib.data();
        auto reload = [this](const Json&) {
            libRev++;
        };
        if (ui::CardBegin("mu.lib", "Songs and stations",
                          "Songs come from a folder on this PC. It is shared by all your servers.")) {
            std::string folder = l["folder"].asStr();
            ui::Mono(folder.empty() ? "No music folder yet." : folder);
            ui::Gap(6.f);
            if (ui::Btn("mu.folder", folder.empty() ? "Choose a folder" : "Change folder", Icon::Folder,
                        folder.empty() ? BtnStyle::Primary : BtnStyle::Ghost)) {
                std::string p = a.PickFolder("Choose your music folder");
                if (!p.empty())
                    a.Do("musicFolder", jobj({{"path", p}}), reload, "Music folder saved.");
            }
            if (!folder.empty()) {
                ImGui::SameLine(0.f, 8.f);
                if (ui::Btn("mu.rescan", "Look again", Icon::Restore, BtnStyle::Ghost))
                    a.Do("musicRescan", Json::object(), reload);
                ImGui::SameLine(0.f, 8.f);
                if (ui::Btn("mu.all", "Play everything", Icon::Play, BtnStyle::Ghost)) {
                    if (channel.empty())
                        Toast("Pick a voice channel first.", false);
                    else
                        a.Do("musicPlayAll", jobj({{"gid", a.Gid()}, {"channelId", channel}}),
                             [this](const Json&) { rev++; });
                }
            }
            ui::Gap(8.f);
            ui::Input("mu.search", "Search", search, "part of a title");
            ui::Gap(6.f);
            const Json& rows = l["rows"];
            size_t show = std::min<size_t>(rows.size(), 60);
            ui::ListResult hit = ui::List(
                "mu.rows", (int)show, 40.f, 320.f,
                [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                    const Json& r = rows.at((size_t)i);
                    DrawIcon(dl, r["radio"].asBool() ? Icon::Signal : Icon::Note,
                             ImVec2(mn.x + 22.f, mn.y + 20.f), 15.f, Fade(col::accent), 1.6f);
                    ui::Cell(dl, mn, 42.f, mx.x - mn.x - 54.f, r["title"].asStr());
                },
                picked);
            if (hit.clicked >= 0)
                picked = hit.clicked;
            if (l["count"].asInt() > (long long)show)
                ui::Note(Plural(l["count"].asInt(), "title") + " found. Search to see the others.");
            bool any = picked >= 0 && picked < (int)show;
            ui::Gap(6.f);
            if (ui::Btn("mu.play", "Play", Icon::Play, BtnStyle::Primary, any))
                PlayRow(a, rows.at((size_t)picked), false);
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("mu.next", "Play next", Icon::Arrow, BtnStyle::Ghost, any))
                PlayRow(a, rows.at((size_t)picked), true);
            if (any && rows.at((size_t)picked)["radio"].asBool()) {
                ImGui::SameLine(0.f, 8.f);
                if (ui::Btn("mu.station.del", "Remove station", Icon::Close, BtnStyle::Ghost)) {
                    a.Do("musicStationRemove", jobj({{"id", rows.at((size_t)picked)["id"].asStr()}}), reload);
                    picked = -1;
                }
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("mu.station", "Add a radio station",
                          "The address of the stream itself (MP3), as the station gives it out. "
                          "YouTube and Spotify don't allow bots to play their music.")) {
            ui::Input("mu.station.name", "Name", stationName, "My favourite radio");
            ui::Gap(6.f);
            ui::Input("mu.station.url", "Address", stationUrl, "https://.../stream.mp3");
            ui::Gap(8.f);
            if (ui::Btn("mu.station.add", "Add station", Icon::Plus))
                a.Do("musicStation", jobj({{"name", stationName}, {"url", stationUrl}}), [this](const Json&) {
                    libRev++;
                    stationName.clear();
                    stationUrl.clear();
                });
        }
        ui::CardEnd();
    }

    int picked = -1;

    bool HasExtra() const override { return true; }

    void Extra(App& a, const std::string&) override { Library(a); }

    void Before(App& a, const std::string& gid) override {
        if (volumeOf != gid)
            channel.clear();
        Player(a, gid);
        ui::Gap(14.f);
    }
};

// Levels
struct LevelsPage : ModulePage {
    Fetch rows;
    int rev = 0;

    LevelsPage() : ModulePage("Levels", "Reward the people who keep your server alive.", {"levels"}) {}

    void Show(App& a) override {
        ModulePage::Show(a);
        rows.Reset();
    }

    bool HasExtra() const override { return true; }

    void Extra(App& a, const std::string& gid) override {
        rows.Ensure(
            a, "levels", jobj({{"gid", gid}}),
            gid + "|" + std::to_string(rev) + "|" + std::to_string((long long)(ImGui::GetTime() / 10.0)));
        const Json& r = rows.data()["rows"];
        if (ui::CardBegin("lv.board", "Leaderboard", "In Discord: /rank and /leaderboard.")) {
            ui::List("lv.rows", (int)r.size(), 40.f, 380.f,
                     [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                         const Json& x = r.at((size_t)i);
                         float w = mx.x - mn.x;
                         ui::Cell(dl, mn, 14.f, 40.f, x["rank"].text(), col::textMute);
                         ui::Cell(dl, mn, 58.f, w * .5f - 62.f, x["name"].asStr());
                         ui::Cell(dl, mn, w * .5f, w * .22f, "Level " + x["level"].text(), col::accent);
                         ui::Cell(dl, mn, w * .74f, w * .24f, Commas(x["xp"].asInt()), col::textDim);
                     });
            ui::Gap(8.f);
            App* ap = &a;
            if (ui::Btn("lv.reset", "Start again from zero", Icon::Restore, BtnStyle::Ghost, r.size() > 0))
                ui::Confirm(
                    "Reset all levels?",
                    "Everybody in this server goes back to level 0. This cannot be undone. Roles that "
                    "were given stay.",
                    "Reset", true, [this, ap, gid]() {
                        ap->Do("levelsReset", jobj({{"gid", gid}}), [this](const Json&) { rev++; });
                    });
        }
        ui::CardEnd();
    }
};

// Giveaways & Polls
struct GiveawaysPage : PageBase {
    Fetch info, list;
    int rev = 0;
    std::string prize, duration = "1d", giveChannel, role;
    double winners = 1, hours = 24;
    std::string question, answers, pollChannel;
    bool many = false;

    void Show(App&) override {
        info.Reset();
        list.Reset();
    }

    void Draw(App& a) override {
        ui::Title("Giveaways & Polls", "Give something away, or ask your server what it thinks.");
        ui::Gap(12.f);
        if (a.ServerBar("gw", true))
            return;
        std::string gid = a.Gid();
        info.Ensure(a, "guildInfo", jobj({{"gid", gid}}), gid);
        list.Ensure(
            a, "giveaways", jobj({{"gid", gid}}),
            gid + "|" + std::to_string(rev) + "|" + std::to_string((long long)(ImGui::GetTime() / 5.0)));
        if (of_ != gid) {
            of_ = gid;
            giveChannel.clear();
            pollChannel.clear();
            role.clear();
        }
        ui::Gap(14.f);
        std::vector<float> w = ui::Columns(2, 16.f);
        const bool premium = a.St()["license"]["premium"].asBool();
        ui::ColumnBegin(w[0]);
        if (premium) {
            Start(a, gid);
            ui::Gap(14.f);
        }
        Poll(a, gid);
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (premium || !Locked(a, "Giveaways"))
            Running(a, gid);
        ui::ColumnEnd();
    }

    void Start(App& a, const std::string& gid) {
        if (ui::CardBegin("gw.new", "New giveaway",
                          "People press a button to take part. In Discord: /giveaway.")) {
            ui::Input("gw.prize", "Prize", prize, "e.g. Discord Nitro");
            ui::Gap(6.f);
            ui::Input("gw.time", "How long", duration, "30m, 12h, 3d, 1w", 130.f);
            ImGui::SameLine(0.f, 14.f);
            ui::Num("gw.winners", "Winners", winners, 1, 20, 130.f);
            ui::Gap(6.f);
            Pick("gw.channel", "Channel", ChannelChoices(info.data(), "Pick a channel..."), giveChannel);
            ui::Gap(6.f);
            Choices r{{"", "Everybody"}};
            for (const Json& x : info.data()["roles"].arr())
                r.push_back({x["id"].asStr(), x["name"].asStr()});
            Pick("gw.role", "Who can take part", r, role);
            ui::Gap(8.f);
            if (ui::Btn("gw.start", "Start the giveaway", Icon::Play)) {
                if (giveChannel.empty())
                    Toast("Pick a channel first.", false);
                else
                    a.Do("giveawayStart",
                         jobj({{"gid", gid},
                               {"channelId", giveChannel},
                               {"prize", prize},
                               {"duration", duration},
                               {"winners", (long long)winners},
                               {"role", role}}),
                         [this](const Json&) {
                             rev++;
                             prize.clear();
                         });
            }
        }
        ui::CardEnd();
    }

    void Poll(App& a, const std::string& gid) {
        if (ui::CardBegin("gw.poll", "New poll", "A real Discord poll. In Discord: /poll.")) {
            ui::Input("gw.question", "Question", question, "What should we play on Friday?");
            ui::Gap(6.f);
            ui::InputMulti("gw.answers", "Answers, one per line (2 to 10)", answers, 92.f);
            ui::Gap(6.f);
            Pick("gw.pollchannel", "Channel", ChannelChoices(info.data(), "Pick a channel..."), pollChannel);
            ui::Gap(6.f);
            ui::Num("gw.hours", "Runs for (hours)", hours, 1, 768, 130.f);
            ui::Gap(6.f);
            ui::Switch("gw.many", "People can pick more than one", &many);
            ui::Gap(8.f);
            if (ui::Btn("gw.ask", "Start the poll", Icon::Play)) {
                if (pollChannel.empty())
                    Toast("Pick a channel first.", false);
                else
                    a.Do("poll",
                         jobj({{"gid", gid},
                               {"channelId", pollChannel},
                               {"question", question},
                               {"answers", answers + "\n"},
                               {"hours", (long long)hours},
                               {"many", many}}),
                         [this](const Json&) {
                             question.clear();
                             answers.clear();
                         });
            }
        }
        ui::CardEnd();
    }

    void Running(App& a, const std::string& gid) {
        const Json& rows = list.data()["rows"];
        if (ui::CardBegin("gw.list", "Your giveaways")) {
            if (!rows.size())
                ui::Text("None yet.", col::textMute);
            for (size_t i = 0; i < rows.size() && i < 15; i++) {
                const Json& g = rows.at(i);
                bool done = g["done"].asBool();
                std::string id = "gw.g" + std::to_string(i), mid = g["id"].asStr();
                if (i) {
                    ui::Gap(4.f);
                    ui::Rule();
                }
                ui::H2(g["prize"].asStr().c_str());
                ui::Note(std::string(done ? "Ended " : "Ends ") + ui::When(g["ends"].asNum()) + "   " +
                         Plural((long long)g["entries"].size(), "entry", "entries") + "   " +
                         (done ? Plural((long long)g["won"].size(), "winner")
                               : Plural(g["winners"].asInt(), "winner")));
                if (ui::Btn((id + ".go").c_str(), done ? "Draw another winner" : "End it now",
                            done ? Icon::Restore : Icon::Square, BtnStyle::Ghost))
                    a.Do(done ? "giveawayReroll" : "giveawayEnd", jobj({{"gid", gid}, {"id", mid}}),
                         [this](const Json&) { rev++; });
            }
        }
        ui::CardEnd();
    }

private:
    std::string of_;
};
}  // namespace

std::unique_ptr<PageBase> MakeFunPage(Page p) {
    switch (p) {
        case Page::Music:
            return std::unique_ptr<PageBase>(new MusicPage());
        case Page::Levels:
            return std::unique_ptr<PageBase>(new LevelsPage());
        case Page::Giveaways:
            return std::unique_ptr<PageBase>(new GiveawaysPage());
        case Page::Rooms:
            return std::unique_ptr<PageBase>(new ModulePage(
                "Voice Rooms", "Voice channels that open when somebody needs one, and close by themselves.",
                {"rooms"}));
        default:
            return nullptr;
    }
}
}  // namespace vg
