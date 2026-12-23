// pages_mod.cpp - Moderation feed, Mod Tools, Cases, Anti-Raid & Setup, Auto Moderation, Mod Buttons, Slash
// Commands (+ the "moderate this person" box)
#include <algorithm>
#include <cmath>
#include "pagekit.h"
#include "pages.h"

namespace vg {

// The "moderate this person" box
namespace pg {
namespace {
struct ActionKind {
    const char* key;
    const char* label;
    const char* desc;
};

const ActionKind kKinds[] = {{"warn", "Warn", "Gives a warning and saves a case."},
                             {"timeout", "Timeout", "Mutes them for a while."},
                             {"untimeout", "Remove timeout", "Lets them talk again."},
                             {"kick", "Kick", "Removes them - they can rejoin."},
                             {"ban", "Ban", "Removes them for good."},
                             {"tempban", "Temp-ban", "Bans for a set time, then unbans."},
                             {"softban", "Soft-ban", "Bans and unbans to wipe their recent messages."},
                             {"unban", "Unban", "Lets a banned person come back."},
                             {"nick", "Change nickname", "Set or clear their nickname."},
                             {"role", "Give / take roles", "Add or remove one or more roles."},
                             {"note", "Add a note", "A private note only moderators see."},
                             {"clearwarns", "Clear warnings", "Forgives all active warnings."}};

bool Needs(const std::string& k, const char* what) {
    std::string w = what;
    if (w == "reason")
        return k != "nick" && k != "role" && k != "note" && k != "clearwarns";
    if (w == "duration")
        return k == "timeout" || k == "tempban";
    if (w == "days")
        return k == "ban" || k == "tempban";
    if (w == "nick")
        return k == "nick";
    if (w == "role")
        return k == "role";
    if (w == "note")
        return k == "note";
    if (w == "dm")
        return k == "warn" || k == "timeout" || k == "kick" || k == "ban" || k == "tempban" || k == "softban";
    return false;
}

bool Danger(const std::string& k) {
    return k == "kick" || k == "ban" || k == "tempban" || k == "softban";
}

struct ActState {
    std::string gid, uid, name, reason, duration = "10m", nick, note, err;
    std::vector<std::string> roles;
    std::vector<ui::Option> allRoles;
    int kind = 0, days = 0, add = 0, dm = 0, tpl = 0;
    bool busy = false, armed = false;
    std::vector<std::string> templates;
};
}  // namespace

void OpenActionDialog(App& a, const std::string& gid, const std::string& uid, const std::string& name,
                      const std::string& kind, std::function<void()> after) {
    auto st = std::make_shared<ActState>();
    st->gid = gid;
    st->uid = uid;
    st->name = name;
    for (size_t i = 0; i < sizeof(kKinds) / sizeof(kKinds[0]); i++)
        if (kind == kKinds[i].key)
            st->kind = (int)i;
    if (kind == "timeout")
        st->duration = "10m";
    else if (kind == "tempban")
        st->duration = "1d";
    Query(a, "templates", jobj({{"gid", gid}}), [st](const Json& t) {
        for (const Json& x : t.arr())
            st->templates.push_back(x.asStr());
    });
    Query(a, "guildInfo", jobj({{"gid", gid}}), [st](const Json& i) { st->allRoles = RoleOptions(i, true); });
    App* ap = &a;
    ui::Dialog d;
    d.title = "Moderate " + name;
    d.width = 540.f;
    d.okText = [st]() {
        return std::string(st->busy ? "Working..." : st->armed ? "Yes, do it" : "Do it");
    };
    d.body = [st]() {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        Avatar(dl, ImVec2(p.x + 18.f, p.y + 20.f), 18.f, col::accentDim, Initial(st->name).c_str());
        Txt(dl, F.body, ImVec2(p.x + 46.f, p.y + 4.f), Fade(col::text),
            Fit(F.body, st->name, ui::Avail() - 60.f).c_str());
        Txt(dl, F.small, ImVec2(p.x + 46.f, p.y + 24.f), Fade(col::textMute), st->uid.c_str());
        ImGui::Dummy(ImVec2(ui::Avail(), 44.f));
        std::vector<std::string> names;
        for (const ActionKind& k : kKinds)
            names.push_back(k.label);
        int before = st->kind;
        ui::Select("ac.kind", "What do you want to do?", st->kind, names);
        if (before != st->kind) {
            st->armed = false;
            st->err.clear();
            std::string k = kKinds[st->kind].key;
            if (k == "timeout")
                st->duration = "10m";
            else if (k == "tempban")
                st->duration = "1d";
        }
        std::string k = kKinds[st->kind].key;
        ui::Note(kKinds[st->kind].desc, col::textDim);
        ui::Gap(8.f);
        if (Needs(k, "reason")) {
            std::vector<std::string> t{"Pick a ready-made reason..."};
            for (const auto& x : st->templates)
                t.push_back(x);
            int ti = 0;
            if (ui::Select("ac.tpl", "Reason", ti, t) && ti > 0)
                st->reason = t[(size_t)ti];
            ui::Input("ac.reason", nullptr, st->reason, "Why? (shown in the case and to them)");
            ui::Gap(8.f);
        }
        if (Needs(k, "duration")) {
            ui::Input("ac.duration", "How long", st->duration, "10m, 2h, 3d, 1w", 200.f);
            ui::Note("Like 10m, 2h, 3d or 1w.", col::textMute);
            ui::Gap(8.f);
        }
        if (Needs(k, "days")) {
            ui::Select("ac.days", "Their messages", st->days,
                       {"Keep their messages", "Delete 1 day of messages", "Delete 7 days of messages"},
                       300.f);
            ui::Gap(8.f);
        }
        if (Needs(k, "nick")) {
            ui::Input("ac.nick", "Nickname", st->nick, "New nickname (empty clears it)");
            ui::Gap(8.f);
        }
        if (Needs(k, "role")) {
            ui::MultiSelect("ac.role", "Roles", st->roles, st->allRoles, "Click to pick roles...");
            ui::Gap(8.f);
            ui::Select("ac.add", "Do what", st->add, {"Give the roles", "Take the roles away"}, 260.f);
            ui::Gap(8.f);
        }
        if (Needs(k, "note")) {
            ui::InputMulti("ac.note", "Note", st->note, 90.f);
            ui::Gap(8.f);
        }
        if (Needs(k, "dm")) {
            ui::Select("ac.dm", "Tell them?", st->dm,
                       {"Use the server's DM setting", "Send them a DM", "Don't DM them"}, 300.f);
            ui::Gap(8.f);
        }
        if (st->armed && !st->busy) {
            ui::Callout("This takes effect straight away. Press the button again to confirm.", 1);
            ui::Gap(6.f);
        }
        if (!st->err.empty()) {
            ui::Callout(st->err, 2);
            ui::Gap(6.f);
        }
    };
    d.onOk = [st, ap, after]() {
        if (st->busy)
            return false;
        std::string k = kKinds[st->kind].key;
        if (Danger(k) && !st->armed) {
            st->armed = true;
            return false;
        }
        st->busy = true;
        st->err.clear();
        Json p = jobj({{"gid", st->gid},
                       {"uid", st->uid},
                       {"kind", k},
                       {"reason", st->reason},
                       {"duration", st->duration},
                       {"deleteDays", st->days == 1   ? 1
                                      : st->days == 2 ? 7
                                                      : 0},
                       {"nick", st->nick},
                       {"roles", Json::array()},
                       {"add", st->add == 0},
                       {"note", st->note}});
        for (const std::string& r : st->roles)
            p["roles"].push(r);
        if (Needs(k, "dm") && st->dm > 0)
            p["dm"] = st->dm == 1;
        ap->C().async("act", p, [st, after](const Controller::Result& r) {
            st->busy = false;
            if (!r.ok) {
                st->err = r.error.empty() ? "Something went wrong." : r.error;
                st->armed = false;
                return;
            }
            Toast(r.data["text"].asStr().empty() ? std::string("Done.") : r.data["text"].asStr(), true);
            ui::CloseDialog();
            if (after)
                after();
        });
        return false;
    };
    ui::OpenDialog(d);
}
}  // namespace pg

namespace {
using namespace pg;

bool NoServer(App& a, const char* id, bool withBot = true) {
    return a.ServerBar(id, withBot);
}

const char* kReducedMsg =
    "Message Content is switched off for your bot, so messages arrive without their text. Turn on 'Message Content Intent' in the Developer Portal (Bot page).";

ImU32 KindTone(const std::string& k) {
    return k == "warn" || k == "timeout"                                     ? col::warn
           : (k == "kick" || k == "ban" || k == "tempban" || k == "softban") ? col::accent
           : k == "unban"                                                    ? col::good
                                                                             : col::accentHi;
}

// Moderation (live feed)
struct Moderation : PageBase {
    Fetch feed, info;
    std::string q;
    int chan = 0;
    bool media = false, hideBots = false;

    void Show(App&) override {
        feed.Reset();
        info.Reset();
    }

    void Draw(App& a) override {
        const Json& s = a.St();
        bool live = s["engine"]["gateway"].asStr() == "online";
        ui::Title(
            "Moderation",
            "A live view of what is being said. Click a name to warn, time out, kick or ban - or delete a message with the x.");
        ui::Tag(live ? "Live" : "Saved messages", live ? col::good : col::textDim, "mod.live");
        ui::Gap(14.f);
        if (s["engine"]["running"].asBool() && s["engine"]["reduced"].asBool()) {
            ui::Callout(kReducedMsg, 1);
            ui::Gap(10.f);
        }
        if (NoServer(a, "mod"))
            return;
        std::string gid = a.Gid();
        info.Ensure(a, "guildInfo", jobj({{"gid", gid}}), gid);
        Choices cc =
            info.Ready(gid) ? ChannelChoices(info.data(), "All channels") : Choices{{"", "All channels"}};
        if (chan >= (int)cc.size())
            chan = 0;
        std::string cid = cc[(size_t)chan].first;
        std::string key = gid + "|" + q + "|" + cid + "|" + (media ? "m" : "") + (hideBots ? "b" : "") + "|" +
                          std::to_string((long long)(ImGui::GetTime() / 2.0));
        feed.Ensure(a, "feed",
                    jobj({{"gid", gid},
                          {"q", q},
                          {"channelId", cid},
                          {"media", media},
                          {"hideBots", hideBots},
                          {"limit", 400}}),
                    key);
        const std::vector<Json>& rows = feed.data()["rows"].arr();
        ui::Gap(14.f);
        if (ui::CardBegin("mod.card")) {
            ui::Input("mod.search", nullptr, q, "Search words or a user ID...", 280.f);
            ImGui::SameLine(0.f, 12.f);
            std::vector<std::string> names;
            for (const auto& c : cc)
                names.push_back(c.second);
            ui::Select("mod.chan", nullptr, chan, names, 220.f);
            ImGui::SameLine(0.f, 14.f);
            ImGui::BeginGroup();
            ui::Nudge(6.f);
            ui::Check("mod.media", "Pictures / files only", &media);
            ImGui::EndGroup();
            ImGui::SameLine(0.f, 14.f);
            ImGui::BeginGroup();
            ui::Nudge(6.f);
            ui::Check("mod.bots", "Hide bots", &hideBots);
            ImGui::EndGroup();
            ui::Gap(10.f);
            if (rows.empty())
                ui::Text(feed.data()["archive"].asBool(true)
                             ? "No messages saved yet. Start the bot and they appear here as people talk."
                             : "Saving messages is switched off (Database page).",
                         col::textMute);
            ui::List(
                "mod.list", (int)rows.size(), 66.f, ui::FillHeight(110.f, 260.f),
                [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                    const Json& m = rows[(size_t)i];
                    bool gone = m["deleted"].asBool();
                    Avatar(dl, ImVec2(mn.x + 30.f, mn.y + 24.f), 15.f, col::accentDim,
                           Initial(m["author_display"].asStr()).c_str());
                    std::string who = m["author_display"].asStr() + (m["is_bot"].asBool() ? "  BOT" : "");
                    float wW = TextSz(F.body, who.c_str()).x;
                    ImVec2 a1(mn.x + 56.f, mn.y + 6.f), b1(mn.x + 56.f + wW, mn.y + 28.f);
                    bool hov = false;
                    ImGui::PushID("who");
                    ImGui::PushID(i);
                    bool who_click = Hit("##who", a1, b1, &hov);
                    ImGui::PopID();
                    ImGui::PopID();
                    DebugPoints()["mod.who#" + std::to_string(i)] =
                        ImVec2((a1.x + b1.x) * .5f, (a1.y + b1.y) * .5f);
                    Txt(dl, F.body, ImVec2(a1.x, mn.y + 8.f), Fade(hov ? col::accentHi : col::text),
                        who.c_str());
                    std::string meta =
                        "#" + (m["channel"].asStr().empty() ? std::string("?") : m["channel"].asStr()) +
                        "  " + ClockIso(m["ts"].asStr()) + (m["edited"].asBool() ? "  edited" : "");
                    Txt(dl, F.small, ImVec2(b1.x + 14.f, mn.y + 11.f), Fade(col::textMute), meta.c_str());
                    std::string body = m["content"].asStr();
                    if (body.empty() && m["media"].size() == 0)
                        body = "(no text)";
                    if (gone)
                        body += "  - deleted";
                    std::string line = body;
                    for (char& c : line)
                        if (c == '\n')
                            c = ' ';
                    Txt(dl, F.body, ImVec2(mn.x + 56.f, mn.y + 32.f),
                        Fade(gone ? col::textMute : col::textDim),
                        Fit(F.body, line, mx.x - mn.x - 150.f).c_str());
                    if (m["media"].size()) {
                        std::string t;
                        for (const Json& x : m["media"].arr())
                            t += (t.empty() ? "" : "  ") + x.at(0).asStr();
                        Txt(dl, F.small, ImVec2(mn.x + 56.f, mn.y + 52.f - 1.f),
                            Fade(IM_COL32(94, 162, 255, 255)), Fit(F.small, t, mx.x - mn.x - 150.f).c_str());
                    }
                    if (!gone) {
                        ImVec2 a2(mx.x - 44.f, mn.y + 14.f), b2(mx.x - 12.f, mn.y + 46.f);
                        bool h2 = false;
                        ImGui::PushID("del");
                        ImGui::PushID(i);
                        bool del = Hit("##del", a2, b2, &h2);
                        ImGui::PopID();
                        ImGui::PopID();
                        DebugPoints()["mod.del#" + std::to_string(i)] =
                            ImVec2((a2.x + b2.x) * .5f, (a2.y + b2.y) * .5f);
                        if (h2)
                            dl->AddRectFilled(a2, b2, Fade(col::accentDim), Corner(8.f));
                        DrawIcon(dl, Icon::Close, ImVec2((a2.x + b2.x) * .5f, (a2.y + b2.y) * .5f), 14.f,
                                 Fade(h2 ? col::accentHi : col::textMute), 1.8f);
                        if (del)
                            AskDelete(a, gid, m);
                    }
                    if (who_click)
                        OpenActionDialog(a, gid, m["author_id"].asStr(), m["author_display"].asStr());
                },
                -1, true);
            ui::Note(Commas((long long)rows.size()) + " shown - " + Commas(feed.data()["total"].asInt()) +
                         " saved for this server",
                     col::textMute);
        }
        ui::CardEnd();
    }

    void AskDelete(App& a, const std::string& gid, const Json& m) {
        std::string cid = m["channel_id"].asStr(), mid = m["id"].asStr(), t = m["content"].asStr();
        App* ap = &a;
        Fetch* f = &feed;
        ui::Confirm("Delete this message?", m["author_display"].asStr() + ": " + Fit(F.body, t, 380.f),
                    "Delete it", true, [ap, f, gid, cid, mid]() {
                        ap->Do("deleteMessage", jobj({{"gid", gid}, {"channelId", cid}, {"messageId", mid}}),
                               [f](const Json&) {
                                   f->b->at = -10;
                                   f->b->key = "~";
                               });
                    });
    }
};

// Mod Tools
struct ModTools : PageBase {
    Fetch info, who;
    std::string query, lastQuery, extra;
    int mode = 0, chan = 0;
    double amount = 50, slow = 0, slowAll = 10;
    std::string whoKey;
    int whoSeq = 0;

    void Show(App&) override {
        info.Reset();
        who.Reset();
        whoKey.clear();
    }

    static const Choices& Modes() {
        static const Choices c = {{"all", "Everything"},
                                  {"humans only", "Only people"},
                                  {"bots only", "Only bots"},
                                  {"from a user", "One person (type below)"},
                                  {"with links", "Messages with links"},
                                  {"with invites", "Invites"},
                                  {"with attachments", "Pictures / files"},
                                  {"with embeds", "Embeds"},
                                  {"containing text", "Containing a word (type below)"}};
        return c;
    }

    void Look(App& a) {
        if (a.Gid().empty()) {
            Toast("Pick a server first.", false);
            return;
        }
        lastQuery = query;
        whoKey = a.Gid() + "|" + query + "|" + std::to_string(++whoSeq);
        who.Reset();
        who.Load(a, "lookup", jobj({{"gid", a.Gid()}, {"user", query}}), whoKey);
    }

    void Refresh(App& a, const std::string& id) {
        whoKey = a.Gid() + "|" + id + "|" + std::to_string(++whoSeq);
        who.Reset();
        who.Load(a, "lookup", jobj({{"gid", a.Gid()}, {"user", id}}), whoKey);
    }

    void Draw(App& a) override {
        ui::Title(
            "Mod Tools",
            "Look someone up, then warn, time out, kick or ban them. Clean up a channel. Lock things down in an emergency.");
        if (NoServer(a, "mt"))
            return;
        std::string gid = a.Gid();
        info.Ensure(a, "guildInfo", jobj({{"gid", gid}}),
                    gid + "|" + std::to_string(a.St()["rev"].asInt() / 8));
        ui::Gap(14.f);
        if (ui::CardBegin("mt.find", "Find a person",
                          "Paste a user ID, an @mention, or type their exact name.")) {
            bool enter = ui::Input("mt.q", nullptr, query, "ID, @mention or name",
                                   std::max(200.f, ui::Avail() - 150.f), false, true);
            ImGui::SameLine(0.f, 10.f);
            if (ui::Btn("mt.look", "Look up", Icon::Search) || enter)
                Look(a);
            if (who.loading())
                ui::Note("Looking...", col::textMute);
            if (who.loaded() && who.data().isObj())
                DrawWho(a, gid, who.data());
            else if (!who.error().empty())
                ui::Note(who.error(), col::warn);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("mt.chan", "Channel tools", "Pick a channel, then clean it up or control it.")) {
            Choices cc = info.loaded() ? ChannelChoices(info.data(), "Pick a channel...")
                                       : Choices{{"", "Pick a channel..."}};
            std::vector<std::string> names;
            for (const auto& c : cc)
                names.push_back(c.second);
            if (chan >= (int)cc.size())
                chan = 0;
            ui::Select("mt.channel", "Channel", chan, names);
            ui::Gap(6.f);
            std::vector<std::string> ms;
            for (const auto& m : Modes())
                ms.push_back(m.second);
            ui::Select("mt.mode", "Delete", mode, ms, std::max(140.f, ui::Avail() - 120.f));
            ImGui::SameLine(0.f, 10.f);
            ui::Num("mt.amount", "How many", amount, 1, 1000, 110.f);
            ui::Input("mt.extra", nullptr, extra, "person or word (for those two choices)");
            ui::Gap(8.f);
            std::string cid = cc[(size_t)chan].first;
            if (ui::Btn("mt.purge", "Delete messages", Icon::Close)) {
                if (cid.empty())
                    Toast("Pick a channel first.", false);
                else {
                    std::string m = Modes()[(size_t)mode].first, ex = extra;
                    long long n = (long long)amount;
                    App* ap = &a;
                    ui::Confirm("Delete up to " + std::to_string(n) + " messages?",
                                "This cannot be undone. Pinned messages are skipped.", "Delete them", true,
                                [ap, gid, cid, m, ex, n]() {
                                    ap->Do("purge",
                                           jobj({{"gid", gid},
                                                 {"channelId", cid},
                                                 {"limit", n},
                                                 {"mode", m},
                                                 {"userId", m == "from a user" ? ex : std::string()},
                                                 {"text", m == "containing text" ? ex : std::string()}}));
                                });
                }
            }
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("mt.lock", "Lock channel", Icon::Ban, BtnStyle::Ghost)) {
                if (cid.empty())
                    Toast("Pick a channel first.", false);
                else
                    a.Do("lockChannel", jobj({{"gid", gid}, {"channelId", cid}, {"lock", true}}));
            }
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("mt.unlock", "Unlock", Icon::Check, BtnStyle::Ghost)) {
                if (cid.empty())
                    Toast("Pick a channel first.", false);
                else
                    a.Do("lockChannel", jobj({{"gid", gid}, {"channelId", cid}, {"lock", false}}));
            }
            ui::Gap(8.f);
            ui::Num("mt.slow", "Slowmode - seconds between messages", slow, 0, 21600, 140.f);
            ui::Gap(4.f);
            if (ui::Btn("mt.slowgo", "Set slowmode", Icon::Clock, BtnStyle::Ghost)) {
                if (cid.empty())
                    Toast("Pick a channel first.", false);
                else
                    a.Do("slowmode", jobj({{"gid", gid}, {"channelId", cid}, {"seconds", (long long)slow}}));
            }
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin(
                "mt.server", "Whole server",
                "Emergency buttons. Lockdown remembers what each channel was before so unlocking puts it back.")) {
            App* ap = &a;
            if (ui::Btn("mt.lockdown", "Lock the whole server", Icon::Alert))
                ui::Confirm("Lock the whole server?",
                            "Nobody without special permissions can talk in any channel until you unlock it.",
                            "Lock it", true,
                            [ap, gid]() { ap->Do("lockdown", jobj({{"gid", gid}, {"lock", true}})); });
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn("mt.unlockdown", "Unlock the server", Icon::Check, BtnStyle::Ghost))
                ap->Do("lockdown", jobj({{"gid", gid}, {"lock", false}}));
            ui::Gap(10.f);
            ui::Num("mt.slowall", "Slowmode for every channel (seconds)", slowAll, 0, 21600, 140.f);
            ui::Gap(4.f);
            if (ui::Btn("mt.slowallgo", "Set it everywhere", Icon::Clock, BtnStyle::Ghost))
                ap->Do("slowmodeAll", jobj({{"gid", gid}, {"seconds", (long long)slowAll}}));
            ui::Gap(10.f);
            ui::Rule();
            const Json& raid = info.data()["raid"];
            bool on = raid["on"].asBool();
            ui::Tag(on ? "Raid mode is ON" : "Raid mode is off", on ? col::accent : col::good, "mt.raidtag");
            ui::Gap(8.f);
            if (ui::Btn("mt.raid", on ? "Turn raid mode off" : "Turn on for 10 minutes", Icon::Shield,
                        on ? BtnStyle::Ghost : BtnStyle::Primary)) {
                if (on)
                    ap->Do("raid", jobj({{"gid", gid}, {"on", false}}), [this](const Json&) {
                        info.b->key = "~";
                        info.b->at = -10;
                    });
                else
                    ui::Confirm(
                        "Turn on raid mode?",
                        "New joins are punished according to your Anti-Raid settings for the next 10 minutes.",
                        "Turn it on", true, [this, ap, gid]() {
                            ap->Do("raid", jobj({{"gid", gid}, {"on", true}, {"minutes", 10}}),
                                   [this](const Json&) {
                                       info.b->key = "~";
                                       info.b->at = -10;
                                   });
                        });
            }
            ui::Gap(10.f);
            ui::Rule();
            if (ui::Btn("mt.templates", "Edit ready-made reasons", Icon::List, BtnStyle::Ghost))
                EditTemplates(a, gid);
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }

    void DrawWho(App& a, const std::string& gid, const Json& i) {
        ui::Gap(12.f);
        ui::Rule();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        Avatar(dl, ImVec2(p.x + 26.f, p.y + 28.f), 24.f, col::accentDim, Initial(i["name"].asStr()).c_str());
        Txt(dl, F.mid, ImVec2(p.x + 62.f, p.y + 8.f), Fade(col::text),
            (i["name"].asStr() + (i["bot"].asBool() ? "  BOT" : "")).c_str());
        Txt(dl, F.small, ImVec2(p.x + 62.f, p.y + 34.f), Fade(col::textMute), i["id"].asStr().c_str());
        ImGui::Dummy(ImVec2(ui::Avail(), 58.f));
        ui::Tag(
            "Account made " + i["created"].asStr() + " (" + std::to_string(i["age_days"].asInt()) + " days)",
            col::textDim, "who.age");
        ImGui::SameLine(0.f, 8.f);
        ui::Tag(i["in_server"].asBool()
                    ? "In server" + (i["joined"].isStr() ? " since " + i["joined"].asStr() : std::string())
                    : "Not in this server",
                i["in_server"].asBool() ? col::good : col::warn, "who.in");
        if (i["banned"].asBool()) {
            ImGui::SameLine(0.f, 8.f);
            ui::Tag("Banned", col::accent, "who.banned");
        }
        if (i["timeout"].isStr()) {
            ImGui::SameLine(0.f, 8.f);
            ui::Tag("Timed out until " + StampIso(i["timeout"].asStr()), col::warn, "who.timeout");
        }
        long long aw = i["active_warns"].asInt();
        ImGui::SameLine(0.f, 8.f);
        ui::Tag(std::to_string(aw) + " active warning" + (aw == 1 ? "" : "s"), aw ? col::warn : col::textDim,
                "who.warns");
        ui::Gap(8.f);
        if (i["roles"].size()) {
            std::string r = "Roles: ";
            for (size_t k = 0; k < i["roles"].size(); k++)
                r += (k ? ", " : "") + i["roles"].at(k).asStr();
            ui::Note(r);
            ui::Gap(4.f);
        }
        std::string id = i["id"].asStr(), nm = i["name"].asStr();
        App* ap = &a;
        auto after = [this, ap, id]() {
            Refresh(*ap, id);
        };
        if (ui::Btn("who.moderate", "Moderate...", Icon::Shield))
            OpenActionDialog(a, gid, id, nm, "warn", after);
        const char* quick[] = {"warn", "timeout", "kick", "ban", "note"};
        const char* ql[] = {"Warn", "Timeout", "Kick", "Ban", "Add note"};
        for (int k = 0; k < 5; k++) {
            ImGui::SameLine(0.f, 8.f);
            if (ui::Btn((std::string("who.") + quick[k]).c_str(), ql[k], Icon::None, BtnStyle::Ghost))
                OpenActionDialog(a, gid, id, nm, quick[k], after);
        }
        if (i["notes"].size()) {
            ui::Gap(10.f);
            ui::H2("Notes");
            for (const Json& n : i["notes"].arr()) {
                ui::Text(n["note"].asStr());
                ui::Note(n["author"].asStr() + " - " + StampIso(n["ts"].asStr()), col::textMute);
                long long nid = n["id"].asInt();
                if (ui::Btn(("who.delnote." + std::to_string(nid)).c_str(), "Delete note", Icon::Close,
                            BtnStyle::Ghost))
                    a.Do("deleteNote", jobj({{"id", nid}}),
                         [this, ap, id](const Json&) { Refresh(*ap, id); });
                ui::Gap(6.f);
            }
        }
    }

    void EditTemplates(App& a, const std::string& gid) {
        auto text = std::make_shared<std::string>();
        auto ready = std::make_shared<bool>(false);
        Query(a, "templates", jobj({{"gid", gid}}), [text, ready](const Json& t) {
            for (const Json& x : t.arr())
                *text += x.asStr() + "\n";
            *ready = true;
        });
        App* ap = &a;
        ui::Dialog d;
        d.title = "Ready-made reasons";
        d.ok = "Save";
        d.width = 520.f;
        d.body = [text, ready]() {
            ui::Note("One reason per line. They show up as a list when you moderate someone.", col::textDim);
            ui::Gap(6.f);
            if (*ready)
                ui::InputMulti("tpl.text", nullptr, *text, 200.f);
            else
                ui::Note("Loading...");
        };
        d.onOk = [text, ap, gid]() {
            Json list = Json::array();
            for (const std::string& l : split(*text, '\n'))
                list.push(l);
            ap->Do("setTemplates", jobj({{"gid", gid}, {"list", list}}), nullptr, "Saved.");
            return true;
        };
        ui::OpenDialog(d);
    }
};

// Cases
struct Cases : PageBase {
    Fetch list;
    std::string search;
    int kind = 0, sel = -1;
    long long rev = 0;

    void Show(App&) override {
        list.Reset();
        sel = -1;
    }

    static const char* Key(int i) {
        static const char* k[] = {"all", "warn",    "timeout", "untimeout", "kick",
                                  "ban", "tempban", "softban", "unban",     "strip"};
        return k[i];
    }

    void Draw(App& a) override {
        ui::Title(
            "Cases",
            "Every warning, timeout, kick and ban gets a numbered case - from the panel, the slash commands, the buttons and Auto Moderation.");
        if (NoServer(a, "cs", false))
            return;
        std::string gid = a.Gid();
        list.Ensure(a, "cases",
                    jobj({{"gid", gid}, {"action", Key(kind)}, {"search", search}, {"limit", 500}}),
                    gid + "|" + Key(kind) + "|" + search + "|" + std::to_string(rev) + "|" +
                        std::to_string((long long)(ImGui::GetTime() / 4.0)));
        const std::vector<Json>& rows = list.data()["rows"].arr();
        ui::Tag(Commas((long long)rows.size()) + " of " + Commas(list.data()["total"].asInt()) + " cases",
                col::accentHi, "cs.count");
        ui::Gap(14.f);
        if (ui::CardBegin("cs.card")) {
            ui::Input("cs.search", nullptr, search, "Search a name, ID, reason or case number...", 340.f);
            ImGui::SameLine(0.f, 12.f);
            ui::Select("cs.kind", nullptr, kind,
                       {"All cases", "Warnings", "Timeouts", "Timeouts removed", "Kicks", "Bans", "Temp-bans",
                        "Soft-bans", "Unbans", "Anti-nuke"},
                       220.f);
            ui::Gap(10.f);
            if (ui::Btn("cs.csv", "Download CSV", Icon::Download, BtnStyle::Ghost))
                SaveCsv(a, gid);
            ui::Gap(10.f);
            if (rows.empty())
                ui::Text("No cases yet.", col::textMute);
            App* ap = &a;
            ui::ListResult lr = ui::List(
                "cs.list", (int)rows.size(), 64.f, ui::FillHeight(60.f, 260.f),
                [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                    const Json& c = rows[(size_t)i];
                    bool act = c["active"].asInt() == 1;
                    float w = mx.x - mn.x;
                    ImU32 tc = Fade(act ? col::text : col::textMute);
                    Txt(dl, F.body, ImVec2(mn.x + 14.f, mn.y + 12.f), tc,
                        ("#" + c["case_no"].text()).c_str());
                    Txt(dl, F.small, ImVec2(mn.x + 14.f, mn.y + 36.f), Fade(col::textMute),
                        StampIso(c["ts"].asStr()).c_str());
                    std::string kd = c["action"].asStr();
                    ImU32 kt = KindTone(kd);
                    ImVec2 ks = TextSz(F.small, kd.c_str());
                    ImVec2 a1(mn.x + 120.f, mn.y + 10.f), b1(a1.x + ks.x + 20.f, a1.y + 22.f);
                    dl->AddRectFilled(a1, b1, Fade(Mix(col::card, kt, 0.2f)), Corner(11.f));
                    TxtC(dl, F.small, a1, b1, Fade(kt), kd.c_str());
                    if (c["expires"].isStr() && !c["expires"].asStr().empty())
                        Txt(dl, F.small, ImVec2(mn.x + 120.f, mn.y + 38.f), Fade(col::textMute),
                            ("until " + StampIso(c["expires"].asStr())).c_str());
                    Txt(dl, F.body, ImVec2(mn.x + 250.f, mn.y + 10.f), tc,
                        Fit(F.body,
                            c["user_name"].asStr().empty() ? c["user_id"].asStr() : c["user_name"].asStr(),
                            w * 0.2f)
                            .c_str());
                    Txt(dl, F.small, ImVec2(mn.x + 250.f, mn.y + 36.f), Fade(col::textMute),
                        c["user_id"].asStr().c_str());
                    // who and why: left out when the window is too narrow (the details button shows them)
                    float whyX = 250.f + w * 0.2f + 14.f, whyW = w - whyX - 190.f;
                    if (whyW > 60.f) {
                        std::string why = c["reason"].asStr().empty() ? "-" : c["reason"].asStr();
                        Txt(dl, F.small, ImVec2(mn.x + whyX, mn.y + 12.f), Fade(col::textDim),
                            Fit(F.small, "by " + c["moderator"].asStr(), whyW).c_str());
                        Txt(dl, F.small, ImVec2(mn.x + whyX, mn.y + 36.f), Fade(col::textDim),
                            Fit(F.small, why, whyW).c_str());
                    }
                    ImVec2 a2(mx.x - 176.f, mn.y + 16.f), b2(mx.x - 56.f, mn.y + 48.f),
                        a3(mx.x - 46.f, mn.y + 16.f), b3(mx.x - 12.f, mn.y + 48.f);
                    bool h2 = false, h3 = false;
                    ImGui::PushID("tg");
                    ImGui::PushID(i);
                    bool tg = Hit("##tg", a2, b2, &h2);
                    ImGui::PopID();
                    ImGui::PopID();
                    ImGui::PushID("ed");
                    ImGui::PushID(i);
                    bool ed = Hit("##ed", a3, b3, &h3);
                    ImGui::PopID();
                    ImGui::PopID();
                    DebugPoints()["cs.toggle#" + std::to_string(i)] =
                        ImVec2((a2.x + b2.x) * .5f, (a2.y + b2.y) * .5f);
                    DebugPoints()["cs.edit#" + std::to_string(i)] =
                        ImVec2((a3.x + b3.x) * .5f, (a3.y + b3.y) * .5f);
                    dl->AddRectFilled(a2, b2, Fade(h2 ? col::cardHi : col::bg), Corner(8.f));
                    dl->AddRect(a2, b2, Fade(col::border), Corner(8.f), 0, 1.f);
                    TxtC(dl, F.small, a2, b2, Fade(col::text), act ? "Revoke" : "Reactivate");
                    dl->AddRectFilled(a3, b3, Fade(h3 ? col::cardHi : col::bg), Corner(8.f));
                    dl->AddRect(a3, b3, Fade(col::border), Corner(8.f), 0, 1.f);
                    DrawIcon(dl, Icon::List, ImVec2((a3.x + b3.x) * .5f, (a3.y + b3.y) * .5f), 14.f,
                             Fade(col::textDim), 1.6f);
                    if (tg)
                        ap->Do("caseToggle", jobj({{"gid", gid}, {"no", c["case_no"].asInt()}}),
                               [this](const Json&) { rev++; });
                    if (ed)
                        EditReason(*ap, gid, c);
                },
                sel);
            if (lr.clicked >= 0) {
                sel = lr.clicked;
                Details(rows[(size_t)lr.clicked]);
            }
        }
        ui::CardEnd();
    }

    void SaveCsv(App& a, const std::string& gid) {
        std::string path = a.PickFile("Save the cases", "*.csv", true, "vanguard_cases.csv");
        if (path.empty())
            return;
        Query(a, "casesCsv", jobj({{"gid", gid}}), [path](const Json& r) {
            try {
                atomicWrite(path, r["csv"].asStr());
                Toast("Saved " + std::to_string(r["count"].asInt()) + " cases.", true);
            } catch (const std::exception& e) {
                Toast(std::string("Couldn't save the file: ") + e.what(), false);
            }
        });
    }

    void EditReason(App& a, const std::string& gid, const Json& c) {
        auto text = std::make_shared<std::string>(c["reason"].asStr());
        long long no = c["case_no"].asInt();
        App* ap = &a;
        ui::Dialog d;
        d.title = "Edit reason of case #" + std::to_string(no);
        d.ok = "Save";
        d.width = 500.f;
        d.body = [text]() {
            ui::InputMulti("cs.reason", "Reason", *text, 110.f);
        };
        d.onOk = [text, ap, gid, no, this]() {
            ap->Do(
                "caseReason", jobj({{"gid", gid}, {"no", no}, {"reason", *text}}),
                [this](const Json&) { rev++; }, "Saved.");
            return true;
        };
        ui::OpenDialog(d);
    }

    void Details(const Json& c) {
        Json cc = c;
        ui::Dialog d;
        d.title = "Case #" + cc["case_no"].text() + " - " + cc["action"].asStr();
        d.ok = "Close";
        d.noCancel = true;
        d.width = 500.f;
        d.body = [cc]() {
            const std::pair<const char*, std::string> kv[] = {
                {"Person", cc["user_name"].asStr() + " (" + cc["user_id"].asStr() + ")"},
                {"Moderator", cc["moderator"].asStr()},
                {"When", StampIso(cc["ts"].asStr())},
                {"Source", cc["source"].asStr()},
                {"Status", cc["active"].asInt() == 1 ? "Active" : "Finished / revoked"},
                {"Until", cc["expires"].asStr().empty() ? "-" : StampIso(cc["expires"].asStr())},
                {"Reason", cc["reason"].asStr().empty() ? "-" : cc["reason"].asStr()}};
            for (const auto& p : kv) {
                ui::Note(p.first, col::textMute);
                ui::Text(p.second);
                ui::Gap(4.f);
            }
        };
        d.onOk = []() {
            return true;
        };
        ui::OpenDialog(d);
    }
};

// Anti-Raid & Setup
struct AntiRaid : PageBase {
    Fetch cfg, info;
    Draft d;
    std::string key;
    std::vector<double> stepWarns, stepMins;
    std::vector<int> stepAct;

    void Show(App&) override {
        cfg.Reset();
        info.Reset();
        d.Clear();
        key.clear();
    }

    void LoadSteps() {
        stepWarns.clear();
        stepMins.clear();
        stepAct.clear();
        for (const Json& s : d.v["escalation"]["steps"].arr()) {
            stepWarns.push_back(s["warns"].asNum());
            stepMins.push_back(s["minutes"].asNum());
            stepAct.push_back(s["action"].asStr() == "kick" ? 1 : s["action"].asStr() == "ban" ? 2 : 0);
        }
    }

    void CollectSteps() {
        Json arr = Json::array();
        for (size_t i = 0; i < stepWarns.size(); i++)
            arr.push(jobj({{"warns", (long long)std::max(1.0, stepWarns[i])},
                           {"action", stepAct[i] == 1   ? "kick"
                                      : stepAct[i] == 2 ? "ban"
                                                        : "timeout"},
                           {"minutes", (long long)std::max(1.0, stepMins[i])}}));
        d.v["escalation"]["steps"] = arr;
    }

    void Draw(App& a) override {
        ui::Title(
            "Anti-Raid & Setup",
            "Protect the server from join floods, welcome newcomers, hand out an automatic role and turn repeat warnings into punishments.");
        if (NoServer(a, "ar"))
            return;
        std::string gid = a.Gid();
        cfg.Ensure(a, "modcfg", jobj({{"gid", gid}}), gid);
        info.Ensure(a, "guildInfo", jobj({{"gid", gid}}), gid);
        if (!cfg.Ready(gid) || !info.Ready(gid)) {
            ui::Gap(10.f);
            ui::Text(cfg.error().empty() ? "Loading the settings..." : cfg.error(), col::textMute);
            return;
        }
        if (!d.loaded || d.owner != gid) {
            d.Set(cfg.data()["cfg"], gid);
            LoadSteps();
        }
        Choices chans = ChannelChoices(info.data());
        const Json& raid = info.data()["raid"];
        bool on = raid["on"].asBool();
        ui::Gap(14.f);
        if (ui::CardBegin(
                "ar.now", "Raid mode right now",
                "Raid mode punishes every new join for a while. It switches itself on when the flood detector below trips.")) {
            ui::Tag(on ? "Raid mode is ON" : "All calm", on ? col::accent : col::good, "ar.state");
            ImGui::SameLine(0.f, 12.f);
            App* ap = &a;
            if (ui::Btn("ar.raid", on ? "Turn it off" : "Turn it on", Icon::Shield,
                        on ? BtnStyle::Ghost : BtnStyle::Primary)) {
                long long mins = (long long)d.N("antiraid.raid_minutes");
                bool lk = d.B("antiraid.lockdown");
                auto go = [ap, gid, on, mins, lk, this]() {
                    ap->Do("raid", jobj({{"gid", gid}, {"on", !on}, {"minutes", mins}, {"lock", lk}}),
                           [this](const Json&) {
                               info.b->key = "~";
                               info.b->at = -10;
                           });
                };
                if (on)
                    go();
                else
                    ui::Confirm("Turn on raid mode?",
                                "New joins will be punished (" + d.S("antiraid.action") + ") for " +
                                    std::to_string(mins) + " minutes.",
                                "Turn it on", true, go);
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("ar.flood", "Join flood detector",
                          "If many accounts join very quickly, Vanguard treats it as a raid.")) {
            DSwitch(d, "ar", "antiraid.enabled", "Detect raids",
                    "Needs the bot online with the Server Members intent.");
            ui::Gap(8.f);
            DNum(d, "ar", "antiraid.joins", "Trip when this many people join...", 2, 100, 100.f);
            Inline("people join within");
            ImGui::SameLine(0.f, 10.f);
            DNum(d, "ar", "antiraid.seconds", "...within (seconds)", 1, 600, 100.f);
            ui::Gap(8.f);
            DPick(d, "ar", "antiraid.action", "Then",
                  {{"kick", "Kick them"},
                   {"ban", "Ban them"},
                   {"timeout", "Time them out"},
                   {"alert only", "Only tell the log"}},
                  260.f);
            ui::Gap(8.f);
            DNum(d, "ar", "antiraid.raid_minutes", "Raid mode lasts (minutes)", 1, 1440, 120.f);
            ui::Gap(8.f);
            DSwitch(d, "ar", "antiraid.lockdown", "Lock the server too",
                    "Also stops everyone from talking while the raid lasts.");
            ui::Gap(8.f);
            DNum(d, "ar", "antiraid.min_age_days", "Brand-new accounts: younger than (days)", 0, 365, 120.f);
            Help("0 means: don't check account age.");
            DPick(d, "ar", "antiraid.age_action", "Then",
                  {{"kick", "Kick them"}, {"ban", "Ban them"}, {"timeout", "Time them out"}}, 260.f);
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin("ar.log", "Mod log & DMs", "Where actions are announced.")) {
            DPick(d, "ar", "modlog_channel", "Mod-log channel", chans);
            Help("Every warning, kick, ban... is posted here as a card.");
            ui::Gap(8.f);
            DSwitch(d, "ar", "dm_on_action", "DM people when they are punished",
                    "They see the reason - fewer arguments later.");
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ui::Gap(14.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("ar.welcome", "Welcome", "Variables: {user} {mention} {server} {count} {id}")) {
            DSwitch(d, "ar", "welcome.enabled", "Welcome new members");
            ui::Gap(8.f);
            DPick(d, "ar", "welcome.channel", "Channel", chans);
            ui::Gap(8.f);
            DArea(d, "ar", "welcome.message", "Message", 70.f);
            ui::Gap(8.f);
            DSwitch(d, "ar", "welcome.dm", "Also DM them");
            ui::Gap(8.f);
            DArea(d, "ar", "welcome.dm_message", "DM message", 70.f);
            ui::Gap(8.f);
            DSwitch(d, "ar", "welcome.leave_enabled", "Say goodbye when someone leaves");
            ui::Gap(8.f);
            DText(d, "ar", "welcome.leave_message", "Goodbye message");
            ui::Gap(10.f);
            if (ui::Btn("ar.test", "Save and send a test", Icon::Chat, BtnStyle::Ghost)) {
                App* ap = &a;
                CollectSteps();
                RunSeq(a,
                       {{"setModcfg", jobj({{"gid", gid}, {"cfg", d.v}})},
                        {"testWelcome", jobj({{"gid", gid}})}},
                       []() { Toast("Test message sent.", true); });
                (void)ap;
            }
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin("ar.role", "Automatic role",
                          "Give every new member one or more roles when they join.")) {
            DSwitch(d, "ar", "autorole.enabled", "Give roles on join",
                    "The bot's own role must sit above them.");
            ui::Gap(8.f);
            DRoles(d, "ar", "autorole.role", "Roles", info.data(), true);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("ar.ladder", "Warning ladder",
                          "Turn piling-up warnings into automatic punishments.")) {
            DSwitch(d, "ar", "escalation.enabled", "Use the ladder");
            ui::Gap(8.f);
            for (size_t i = 0; i < stepWarns.size(); i++) {
                std::string id = "ar.step" + std::to_string(i);
                ImGui::PushID((int)i);
                ui::Num((id + ".warns").c_str(), "At warnings", stepWarns[i], 1, 99, 90.f);
                ImGui::SameLine(0.f, 10.f);
                ui::Select((id + ".act").c_str(), "Then", stepAct[i], {"Time out", "Kick", "Ban"}, 130.f);
                ImGui::SameLine(0.f, 10.f);
                ui::Num((id + ".mins").c_str(), "Minutes (timeouts)", stepMins[i], 1, 40320, 100.f);
                ImGui::SameLine(0.f, 10.f);
                ui::Wrap(120.f);
                ImGui::BeginGroup();
                ui::Nudge(18.f);
                if (ui::Btn((id + ".remove").c_str(), "Remove", Icon::Close, BtnStyle::Ghost)) {
                    stepWarns.erase(stepWarns.begin() + (long)i);
                    stepMins.erase(stepMins.begin() + (long)i);
                    stepAct.erase(stepAct.begin() + (long)i);
                    ImGui::EndGroup();
                    ImGui::PopID();
                    break;
                }
                ImGui::EndGroup();
                ImGui::PopID();
                ui::Gap(6.f);
            }
            if (ui::Btn("ar.addstep", "Add a step", Icon::Plus, BtnStyle::Ghost)) {
                stepWarns.push_back(stepWarns.empty() ? 3 : stepWarns.back() + 2);
                stepMins.push_back(60);
                stepAct.push_back(0);
            }
            ui::Gap(8.f);
            DNum(d, "ar", "escalation.expire_days", "Warnings expire after (days)", 0, 3650, 120.f);
            Help("0 means they never expire.");
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("ar.bar")) {
            ui::Note("Changes are saved when you press Save.");
            if (ui::Btn("ar.save", "Save settings", Icon::Check)) {
                CollectSteps();
                Fetch* cf = &cfg;
                Draft* dd = &d;
                App* ap = &a;
                ap->Do(
                    "setModcfg", jobj({{"gid", gid}, {"cfg", d.v}}),
                    [cf, dd, gid, this](const Json& r) {
                        dd->Set(r, gid);
                        LoadSteps();
                        cf->b->key = "~";
                    },
                    "Saved.");
            }
        }
        ui::CardEnd();
    }
};

// Auto Moderation
struct AutoModPage : PageBase {
    Fetch cfg, info, acts;
    Draft d;
    std::string test, testResult;
    bool testHit = false;

    void Show(App&) override {
        cfg.Reset();
        info.Reset();
        acts.Reset();
        d.Clear();
        testResult.clear();
    }

    void Save(App& a, const std::string& gid, bool quiet) {
        Draft* dd = &d;
        a.Do(
            "setAutomod", jobj({{"gid", gid}, {"settings", d.v}}),
            [dd, gid](const Json& r) {
                dd->v = r;
                (void)gid;
            },
            quiet ? (d.B("enabled") ? "Auto Moderation is on." : "Auto Moderation is off.") : "Saved.");
    }

    void Draw(App& a) override {
        ui::Title(
            "Auto Moderation",
            "Vanguard reads messages and deals with rule-breakers by itself: delete, then warn, time out, kick or ban if they keep going.");
        if (NoServer(a, "am"))
            return;
        std::string gid = a.Gid();
        cfg.Ensure(a, "automod", jobj({{"gid", gid}}), gid);
        info.Ensure(a, "guildInfo", jobj({{"gid", gid}}), gid);
        acts.Ensure(a, "actions", jobj({{"gid", gid}, {"limit", 200}}),
                    gid + "|" + std::to_string((long long)(ImGui::GetTime() / 4.0)));
        if (!cfg.Ready(gid) || !info.Ready(gid)) {
            ui::Gap(10.f);
            ui::Text(cfg.error().empty() ? "Loading the rules..." : cfg.error(), col::textMute);
            return;
        }
        if (!d.loaded || d.owner != gid)
            d.Set(cfg.data()["settings"], gid);
        Choices chans = ChannelChoices(info.data(), "Use the mod-log channel");
        ui::Gap(14.f);
        if (ui::CardBegin(
                "am.master", "Auto Moderation",
                "The master switch. Rules below only run while this is on and the bot is online.")) {
            if (DSwitch(d, "am", "enabled", "Auto Moderation on"))
                Save(a, gid, true);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("am.catch", "What to catch")) {
            DSwitch(
                d, "am", "badwords_on", "Bad words",
                "Also catches sneaky spellings like b4dw0rd. Put a * after a word to catch longer ones too: scam*. No * needed for a plain word.");
            DArea(d, "am", "badwords", "Your word list (commas or new lines)", 70.f);
            ui::Gap(8.f);
            DSwitch(d, "am", "invites_on", "Discord invites", "Stops advertising other servers.");
            ui::Gap(8.f);
            DSwitch(d, "am", "links_on", "Links", "Only the sites listed below are allowed.");
            DArea(d, "am", "links_allow", "Allowed sites", 60.f);
            ui::Gap(8.f);
            DSwitch(d, "am", "mentions_on", "Mention spam");
            DNum(d, "am", "mentions_max", "Most mentions in one message", 1, 50, 100.f);
            ui::Gap(8.f);
            DSwitch(d, "am", "caps_on", "SHOUTING");
            DNum(d, "am", "caps_pct", "Too many capitals above (%)", 10, 100, 100.f);
            ui::Gap(8.f);
            DSwitch(d, "am", "spam_on", "Fast spam");
            DNum(d, "am", "spam_count", "More than (messages)", 2, 50, 100.f);
            ImGui::SameLine(0.f, 10.f);
            DNum(d, "am", "spam_seconds", "in (seconds)", 1, 120, 100.f);
            ui::Gap(8.f);
            DSwitch(d, "am", "dupes_on", "Repeated messages");
            DNum(d, "am", "dupes_count", "Same message this many times in a row", 2, 50, 100.f);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("am.more", "More to catch")) {
            DSwitch(d, "am", "scams_on", "Scam links",
                    "Fake Discord and Steam addresses, like dlscord-nitro.com.");
            ui::Gap(8.f);
            DSwitch(d, "am", "masked_on", "Hidden links", "Text that hides where a link really goes.");
            ui::Gap(8.f);
            DSwitch(d, "am", "files_on", "Dangerous files");
            DText(d, "am", "files", "File types that are not allowed", "exe, bat, scr");
            ui::Gap(8.f);
            DSwitch(d, "am", "emoji_on", "Emoji spam");
            DNum(d, "am", "emoji_max", "Most emoji in one message", 1, 200, 100.f);
            ui::Gap(8.f);
            DSwitch(d, "am", "lines_on", "Walls of text");
            DNum(d, "am", "lines_max", "Most lines in one message", 2, 200, 100.f);
            ui::Gap(8.f);
            DSwitch(d, "am", "spoilers_on", "Spoiler spam");
            DNum(d, "am", "spoilers_max", "Most spoilers in one message", 1, 100, 100.f);
            ui::Gap(8.f);
            DSwitch(d, "am", "zalgo_on", "Glitch text",
                    "Letters covered in stacked marks that nobody can read.");
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin(
                "am.what", "What happens",
                "Each person has strikes that fade after a while. The first break only deletes; more of them climb the ladder.")) {
            DSwitch(d, "am", "delete", "Delete the message");
            ui::Gap(8.f);
            DSwitch(d, "am", "warn_dm", "Tell them why in a DM");
            ui::Gap(8.f);
            DNum(d, "am", "timeout_after", "Time out after (strikes)", 0, 100, 100.f);
            ImGui::SameLine(0.f, 10.f);
            DNum(d, "am", "timeout_minutes", "for (minutes)", 1, 40320, 110.f);
            Help("0 turns this step off.");
            ui::Gap(8.f);
            DNum(d, "am", "kick_after", "Kick after (strikes)", 0, 100, 100.f);
            ui::Gap(8.f);
            DNum(d, "am", "ban_after", "Ban after (strikes)", 0, 100, 100.f);
            ui::Gap(8.f);
            DNum(d, "am", "strike_hours", "Strikes fade after (hours)", 1, 720, 100.f);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("am.ex", "Exceptions & log")) {
            DSwitch(
                d, "am", "ignore_mods", "Ignore moderators",
                "Anyone who can manage messages is skipped. In #rules and other staff-only channels they always are.");
            ui::Gap(8.f);
            DRoles(d, "am", "exempt_roles", "Skip these roles", info.data(), false);
            ui::Gap(8.f);
            DText(d, "am", "exempt_channels", "Skip these channels", "channel names, comma separated");
            ui::Gap(8.f);
            DPick(d, "am", "log_channel", "Where to report", chans);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("am.try", "Try it",
                          "Check what the current rules would do - nothing is sent anywhere.")) {
            bool enter = ui::Input("am.test", nullptr, test, "Type a message to test the rules...",
                                   std::max(120.f, ui::Avail() - 130.f), false, true);
            ImGui::SameLine(0.f, 10.f);
            bool go = ui::Btn("am.testgo", "Test", Icon::Bolt, BtnStyle::Ghost);
            if (go || enter)
                Query(a, "automodTest", jobj({{"gid", gid}, {"settings", d.v}, {"text", test}}),
                      [this](const Json& r) {
                          testResult = r["text"].asStr();
                          testHit = !r["hit"].asStr().empty();
                      });
            if (!testResult.empty())
                ui::Text(testResult, testHit ? col::warn : col::good);
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("am.recent", "Recent catches", "The latest Auto Moderation entries in the log.")) {
            std::vector<const Json*> hits;
            const std::vector<Json>& all = acts.data()["rows"].arr();
            // the log names who acted: "AutoMod" for what the rules caught
            for (size_t i = all.size(); i-- > 0 && hits.size() < 8;)
                if (lower(all[i]["who"].asStr()).find("automod") != std::string::npos)
                    hits.push_back(&all[i]);
            if (hits.empty())
                ui::Note("Nothing caught yet.", col::textMute);
            for (const Json* h : hits) {
                ui::Text((*h)["text"].asStr());
                ui::Note(StampIso((*h)["ts"].asStr()), col::textMute);
                ui::Gap(4.f);
            }
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("am.bar")) {
            ui::Note("Press Save to keep your changes.");
            if (ui::Btn("am.save", "Save rules", Icon::Check))
                Save(a, gid, false);
        }
        ui::CardEnd();
    }
};

// Mod Buttons
struct ModButtons : PageBase {
    Fetch info, btn;
    Draft d;
    int chan = 0;
    bool chanSet = false;

    void Show(App&) override {
        info.Reset();
        btn.Reset();
        d.Clear();
        chanSet = false;
        chan = 0;
    }

    void Draw(App& a) override {
        ui::Title(
            "Mod Buttons",
            "Post a panel of buttons in a private moderator channel. Moderators press a button instead of typing a command.");
        if (NoServer(a, "mb", false))
            return;
        std::string gid = a.Gid();
        info.Ensure(a, "guildInfo", jobj({{"gid", gid}}), gid);
        btn.Ensure(a, "buttons", jobj({{"gid", gid}}), gid);
        if (!info.Ready(gid) || !btn.Ready(gid)) {
            ui::Gap(10.f);
            ui::Text("Loading...", col::textMute);
            return;
        }
        if (!d.loaded || d.owner != gid) {
            d.Set(btn.data(), gid);
            chanSet = false;
        }
        Choices cc = ChannelChoices(info.data(), "Pick a channel...");
        if (!chanSet) {
            int ix = IndexOf(cc, d.S("channel"));
            chan = ix < 0 ? 0 : ix;
            chanSet = true;
        }
        if (!btn.data()["message"].asStr().empty()) {
            ui::Gap(10.f);
            ui::Callout("A panel is already posted. Posting again makes a new one.", 0);
        }
        ui::Gap(14.f);
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("mb.post", "Post the panel", "Pick a private channel only moderators can see.")) {
            std::vector<std::string> names;
            for (const auto& c : cc)
                names.push_back(c.second);
            ui::Select("mb.channel", "Channel", chan, names);
            ui::Gap(10.f);
            if (ui::Btn("mb.postgo", "Post the panel", Icon::Wrench)) {
                if (chan <= 0)
                    Toast("Pick a channel first.", false);
                else
                    a.Do("postButtons", jobj({{"gid", gid}, {"channelId", cc[(size_t)chan].first}}));
            }
            ui::Gap(12.f);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 p = ImGui::GetCursorScreenPos();
            float ww = ui::Avail();
            dl->AddRectFilled(p, ImVec2(p.x + ww, p.y + 122.f), Fade(col::bg), Corner(10.f));
            dl->AddRect(p, ImVec2(p.x + ww, p.y + 122.f), Fade(col::border), Corner(10.f), 0, 1.f);
            Txt(dl, F.body, ImVec2(p.x + 14.f, p.y + 10.f), Fade(col::text), "Moderation Panel");
            Txt(dl, F.small, ImVec2(p.x + 14.f, p.y + 32.f), Fade(col::textMute),
                "Staff only. Replies are only visible to you.");
            const char* names2[] = {"Timeout",  "Untimeout", "Kick",
                                    "Ban",      "Lock",      "Unlock",
                                    "Slowmode", "Purge",     "Auto Moderation ON/OFF",
                                    "Stats"};
            float x = p.x + 14.f, y = p.y + 56.f;
            for (const char* n : names2) {
                float tw = TextSz(F.small, n).x + 18.f;
                if (x + tw > p.x + ww - 10.f) {
                    x = p.x + 14.f;
                    y += 30.f;
                }
                dl->AddRectFilled(ImVec2(x, y), ImVec2(x + tw, y + 24.f), Fade(col::accentDim), Corner(6.f));
                TxtC(dl, F.small, ImVec2(x, y), ImVec2(x + tw, y + 24.f), Fade(col::text), n);
                x += tw + 6.f;
            }
            ImGui::Dummy(ImVec2(ww, 126.f));
        }
        ui::CardEnd();
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin(
                "mb.who", "Who can press them",
                "People with Discord's own moderation permissions can always use the buttons. You can allow extra roles for everyday actions (timeouts, warnings, notes, deleting messages, nicknames).")) {
            DRoles(d, "mb", "roles", "Extra roles", info.data(), false);
            ui::Gap(8.f);
            if (ui::Btn("mb.save", "Save", Icon::Check, BtnStyle::Ghost))
                a.Do("setButtons", jobj({{"gid", gid}, {"roles", d.S("roles")}}), nullptr, "Saved.");
            ui::Gap(10.f);
            ui::Callout(
                "Banning, kicking, locking and raid mode still need the matching Discord permission - extra roles can't skip that.",
                0);
        }
        ui::CardEnd();
        ui::ColumnEnd();
    }
};

// Slash commands
struct Slash : PageBase {
    Fetch cmds, mods;
    std::string q;
    bool registered = false;

    void Show(App&) override {
        cmds.Reset();
        mods.Reset();
    }

    void Draw(App& a) override {
        cmds.Ensure(a, "commandList", Json::object(), "x");
        mods.Ensure(a, "modules", Json::object(), std::to_string((long long)(ImGui::GetTime() / 5.0)));
        for (const Json& m : mods.data()["list"].arr())
            if (m["id"].asStr() == "slash")
                registered = m["on"].asBool();
        const std::vector<Json>& all = cmds.data().arr();
        ui::Title(
            "Slash Commands",
            "Type / in Discord to use these. Register them once - and again whenever you update Vanguard.");
        ui::Tag(std::to_string(all.size()) + " commands" + (registered ? " - registered" : ""),
                registered ? col::good : col::textDim, "sl.count");
        ui::Gap(14.f);
        ui::Callout(
            "Slash commands answer only while the bot is online (Start bot). Register them once so they appear in Discord's list.",
            0);
        ui::Gap(12.f);
        if (ui::Btn("sl.register", "Register with Discord", Icon::Download))
            a.Do("registerCommands", Json::object(), [this](const Json&) {
                registered = true;
                mods.Reset();
            });
        ImGui::SameLine(0.f, 14.f);
        ImGui::BeginGroup();
        a.BotButton();
        ImGui::EndGroup();
        ui::Gap(14.f);
        std::vector<const Json*> rows;
        std::string f = lower(q);
        for (const Json& c : all)
            if (f.empty() || c["name"].asStr().find(f) != std::string::npos ||
                lower(c["description"].asStr()).find(f) != std::string::npos)
                rows.push_back(&c);
        if (ui::CardBegin("sl.card")) {
            ui::Input("sl.search", nullptr, q, "Search commands...", 320.f);
            ui::Gap(10.f);
            ui::ListResult lr =
                ui::List("sl.list", (int)rows.size(), 52.f, ui::FillHeight(60.f, 240.f),
                         [&](int i, ImDrawList* dl, ImVec2 mn, ImVec2 mx, bool) {
                             const Json& c = *rows[(size_t)i];
                             std::string opts;
                             for (const Json& o : c["options"].arr())
                                 opts += (opts.empty() ? "" : " ") + std::string("<") + o.asStr() + ">";
                             Txt(dl, F.body, ImVec2(mn.x + 16.f, mn.y + 8.f), Fade(col::accentHi),
                                 ("/" + c["name"].asStr()).c_str());
                             if (!opts.empty())
                                 Txt(dl, F.small,
                                     ImVec2(mn.x + 24.f + TextSz(F.body, ("/" + c["name"].asStr()).c_str()).x,
                                            mn.y + 11.f),
                                     Fade(col::textMute), opts.c_str());
                             Txt(dl, F.small, ImVec2(mn.x + 16.f, mn.y + 31.f), Fade(col::textDim),
                                 Fit(F.small, c["description"].asStr(), mx.x - mn.x - 200.f).c_str());
                             if (!c["perm"].asStr().empty())
                                 TxtR(dl, F.small, ImVec2(mx.x - 16.f, mn.y + 20.f), Fade(col::textMute),
                                      c["perm"].asStr().c_str());
                         });
            if (lr.clicked >= 0) {
                ImGui::SetClipboardText(("/" + rows[(size_t)lr.clicked]->operator[]("name").asStr()).c_str());
                Toast("Copied /" + (*rows[(size_t)lr.clicked])["name"].asStr(), true);
            }
        }
        ui::CardEnd();
    }
};

}  // namespace

std::unique_ptr<PageBase> MakeModPage(Page p) {
    switch (p) {
        case Page::Moderation:
            return std::make_unique<Moderation>();
        case Page::ModTools:
            return std::make_unique<ModTools>();
        case Page::Cases:
            return std::make_unique<Cases>();
        case Page::AntiRaid:
            return std::make_unique<AntiRaid>();
        case Page::AutoMod:
            return std::make_unique<AutoModPage>();
        case Page::ModButtons:
            return std::make_unique<ModButtons>();
        case Page::Slash:
            return std::make_unique<Slash>();
        default:
            return nullptr;
    }
}

}  // namespace vg
