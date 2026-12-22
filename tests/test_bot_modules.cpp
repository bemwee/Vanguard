// The optional modules: settings, event log, anti-nuke, tickets, reports, panels, automation, bulk actions,
// numbers - all against the fake Discord.
#include "../src/core/modules.h"
#include "../src/core/perms.h"
#include "../src/core/streamer.h"
#include "botrig.h"
using namespace vg;
using namespace rig;

static void setMod(Rig& r, const std::string& id, Json c) {
    c["enabled"] = true;
    r.E().modules.save("1", id, c);
}

static Json who(Rig& r, const std::string& uid) {
    Json m = r.member(uid);
    m["permissions"] = std::to_string(r.E().cache.perms("1", m, "100"));
    return m;
}

static Json click(Rig& r, const std::string& uid, const std::string& id, const std::string& cid) {
    static int n = 0;
    n++;
    return jobj({{"id", "b" + std::to_string(n)},
                 {"token", "bt" + std::to_string(n)},
                 {"application_id", "5"},
                 {"type", 3},
                 {"guild_id", "1"},
                 {"channel_id", cid},
                 {"member", who(r, uid)},
                 {"data", jobj({{"custom_id", id}, {"component_type", 2}})}});
}

static std::string press(Rig& r, const std::string& uid, const std::string& id,
                         const std::string& cid = "100") {
    return r.E().modules.button(click(r, uid, id, cid), id);
}

static std::string pressErr(Rig& r, const std::string& uid, const std::string& id,
                            const std::string& cid = "100") {
    return errOf([&] { press(r, uid, id, cid); });
}

static std::string cards(Rig& r, const std::string& cid) {
    r.E().modules.tick();
    std::string s;
    for (auto& m : r.sentTo(cid))
        s += m.dump();
    return s;
}

static Json ev(Json d) {
    d["guild_id"] = "1";
    return d;
}

/// what Discord sends after the bot asked for the member list
static void knowEveryone(Rig& r) {
    Json l = Json::array();
    {
        std::lock_guard<std::recursive_mutex> g(r.d.mu);
        for (auto& kv : r.d.guilds["1"].members)
            l.push(kv.second);
    }
    r.E().dispatch("GUILD_MEMBERS_CHUNK", ev(jobj({{"members", l}})));
}

static void leave(Rig& r, const std::string& uid) {
    Json m = r.member(uid);
    {
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        r.d.guilds["1"].members.erase(uid);
    }
    r.E().dispatch("GUILD_MEMBER_REMOVE", ev(jobj({{"user", m["user"]}})));
}

TEST(modules_settings_are_always_valid) {
    CHECK_EQ(modules::defs().size(), (size_t)17);
    std::set<std::string> ids;
    for (const auto& m : modules::defs()) {
        CHECK(ids.insert(m.id).second);
        CHECK(!m.name.empty() && !m.about.empty());
        CHECK_EQ(m.fields[0].key, "enabled");
        // everything is off until somebody switches it on
        Json d = modules::normalize(m.id, Json());
        CHECK(!d["enabled"].asBool(true));
        CHECK_EQ(modules::missing(m.id, d), "");
        for (const auto& f : m.fields) {
            CHECK(d.has(f.key));
            if (f.type == "num")
                CHECK(f.lo < f.hi && d[f.key].asInt() >= f.lo && d[f.key].asInt() <= f.hi);
        }
        Json junk = Json::object();
        for (const auto& f : m.fields)
            junk[f.key] = jarr({1, "x"});
        // damaged settings fall back to the defaults
        junk["items"] = "nonsense";
        CHECK_EQ(modules::normalize(m.id, junk).dump(), d.dump());
        CHECK_EQ(modules::normalize(m.id, d).dump(), d.dump());
        if (!m.needs.empty()) {
            d["enabled"] = true;
            CHECK(!modules::missing(m.id, d).empty());
        }
    }
    CHECK_EQ(modules::normalize("antinuke", jobj({{"bans", 9999}}))["bans"].asInt(), 100LL);
    CHECK_EQ(modules::normalize("antinuke", jobj({{"action", "explode"}}))["action"].asStr(), "strip roles");
    Json many = Json::array();
    for (int i = 0; i < 80; i++)
        many.push(jobj({{"name", "t" + std::to_string(i)}, {"text", "x"}}));
    CHECK_EQ(modules::normalize("tags", jobj({{"items", many}}))["items"].size(), (size_t)50);
    CHECK_EQ(modules::dehoist("!!! Bob"), "Bob");
    CHECK_EQ(modules::dehoist("[ABC] Bob"), "[ABC] Bob");
    CHECK_EQ(modules::dehoist("_bob"), "_bob");
    CHECK_EQ(modules::dehoist("!!!"), "");
    CHECK(modules::riskyRole(P::BAN_MEMBERS));
    CHECK(modules::riskyRole(P::ADMINISTRATOR));
    CHECK(!modules::riskyRole(P::SEND_MESSAGES));
    CHECK(contains(modules::missing(
                       "autoreply",
                       jobj({{"enabled", true}, {"items", jarr({jobj({{"trigger", "x"}, {"reply", ""}})})}})),
                   "still needs"));
}

TEST(modules_eventlog_records_what_happens) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    knowEveryone(r);
    setMod(r, "eventlog", jobj({{"channel", "101"}, {"voice", true}, {"ignore", "secret, #hidden"}}));
    Json m = r.post("21", "first text");
    e.dispatch("MESSAGE_CREATE", m);
    Json m2 = m;
    m2["content"] = "changed text";
    e.dispatch("MESSAGE_UPDATE", m2);
    e.dispatch("MESSAGE_DELETE", ev(jobj({{"id", m["id"]}, {"channel_id", "100"}})));
    e.dispatch("GUILD_MEMBER_UPDATE",
               ev(jobj({{"user", r.member("21")["user"]}, {"nick", "Ally"}, {"roles", jarr({"50"})}})));
    e.dispatch("CHANNEL_CREATE", ev(jobj({{"id", "777"}, {"name", "fresh"}, {"type", 0}})));
    e.dispatch("CHANNEL_UPDATE", ev(jobj({{"id", "777"}, {"name", "renamed"}, {"type", 0}})));
    e.dispatch("CHANNEL_DELETE", ev(jobj({{"id", "777"}, {"name", "renamed"}, {"type", 0}})));
    e.dispatch("GUILD_ROLE_DELETE", ev(jobj({{"role_id", "80"}})));
    e.dispatch("GUILD_BAN_ADD", ev(jobj({{"user", r.member("22")["user"]}})));
    for (const char* c : {"102", "102", ""})
        e.dispatch(
            "VOICE_STATE_UPDATE",
            ev(jobj({{"user_id", "21"}, {"channel_id", *c ? Json(c) : Json()}, {"member", r.member("21")}})));
    leave(r, "22");
    std::string log = cards(r, "101");
    for (const char* t :
         {"Message edited", "first text", "changed text", "Message deleted", "Nickname changed", "Ally",
          "Roles changed", "Channel created", "Channel renamed", "Channel deleted", "Role deleted", "Boss",
          "Member banned", "Joined voice", "Left voice", "Member left"}) {
        if (!contains(log, t))
            std::printf("  missing: %s\n", t);
        CHECK(contains(log, t));
    }
    size_t joins = 0;
    for (size_t p = 0; (p = log.find("Joined voice", p)) != std::string::npos; p++)
        joins++;
    // muting yourself is not joining again
    CHECK_EQ(joins, (size_t)1);
    // a link preview arriving is not an edit, and ignored channels stay quiet
    size_t before = r.sentTo("101").size();
    Json p = r.post("21", "see example.com");
    e.dispatch("MESSAGE_CREATE", p);
    e.dispatch("MESSAGE_UPDATE", p);
    r.d.addChannel("1", "104", "secret");
    e.ensureGuild("1", true);
    Json s = r.post("21", "x", "104");
    e.dispatch("MESSAGE_CREATE", s);
    e.dispatch("MESSAGE_DELETE", ev(jobj({{"id", s["id"]}, {"channel_id", "104"}})));
    e.modules.tick();
    CHECK_EQ(r.sentTo("101").size(), before);
    // a burst goes out together, at most 10 cards per message, none lost
    for (int i = 0; i < 25; i++)
        e.dispatch("CHANNEL_CREATE",
                   ev(jobj({{"id", std::to_string(8000 + i)}, {"name", "burst"}, {"type", 0}})));
    e.modules.tick();
    size_t n = 0;
    auto all = r.sentTo("101");
    for (size_t i = before; i < all.size(); i++) {
        CHECK(all[i]["embeds"].size() <= 10);
        n += all[i]["embeds"].size();
    }
    CHECK_EQ(n, (size_t)25);
}

TEST(modules_antinuke_stops_a_rogue_moderator) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    setMod(r, "antinuke", jobj({{"channels", 2}, {"channel", "101"}, {"trusted", "23"}}));
    auto audit = [&](const char* uid, int type) {
        e.dispatch("GUILD_AUDIT_LOG_ENTRY_CREATE",
                   ev(jobj({{"id", "1"}, {"user_id", uid}, {"action_type", type}})));
    };
    // the third is one too many
    audit("11", 12);
    audit("11", 12);
    CHECK_EQ(r.member("11")["roles"].size(), (size_t)1);
    audit("11", 12);
    CHECK_EQ(r.member("11")["roles"].size(), (size_t)0);
    CHECK(contains(cards(r, "101"), "Anti-nuke"));
    CHECK_EQ(r.dmsTo("10").size(), (size_t)1);
    CHECK_EQ(e.store.getCase("1", 1)["action"].asStr(), "strip");
    // the owner, trusted people and the bot itself are safe
    for (int i = 0; i < 9; i++) {
        audit("10", 12);
        audit("23", 12);
        audit("900", 12);
    }
    CHECK_EQ(r.member("23")["roles"].size(), (size_t)1);
    CHECK_EQ(e.store.caseCount("1"), (size_t)1);
    // it counts through Vanguard's own commands too: bans by one moderator
    r.d.addMember("1", "12", "mod2", {"50"});
    for (int i = 0; i < 4; i++)
        r.d.addMember("1", std::to_string(300 + i), "v" + std::to_string(i));
    e.ensureGuild("1", true);
    setMod(r, "antinuke", jobj({{"bans", 2}, {"action", "kick"}}));
    for (int i = 0; i < 3; i++) {
        Act a = r.act(std::to_string(300 + i), "x");
        a.by = "mod2";
        a.actor = who(r, "12");
        e.mod.ban(a);
    }
    CHECK(r.member("12").isNull());
}

TEST(modules_tickets_from_button_to_transcript) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    CHECK(contains(errOf([&] { e.modules.postPanel("1", "tickets", "100", "x"); }), "Switch the module on"));
    setMod(r, "tickets", jobj({{"staff", "50"}, {"category", "103"}, {"channel", "101"}}));
    e.modules.postPanel("1", "tickets", "100", "admin");
    CHECK(contains(r.sentTo("100").back().dump(), "vg:ticket:open"));
    CHECK(contains(errOf([&] { e.modules.postPanel("1", "tickets", "102", "x"); }), "text channel"));
    std::string t = press(r, "21", "vg:ticket:open");
    Json row = e.modules.tickets("1").at(0);
    std::string cid = row["channel"].asStr();
    CHECK(contains(t, cid));
    CHECK(row["open"].asBool());
    Json ch;
    for (auto& c : r.d.guilds["1"].channels)
        if (c["id"].asStr() == cid)
            ch = c;
    CHECK_EQ(ch["parent_id"].asStr(), "103");
    bool hidden = false, mine = false, staff = false;
    for (const Json& o : ch["permission_overwrites"].arr()) {
        bool view = hasPerm(o["allow"], P::VIEW_CHANNEL);
        std::string id = o["id"].asStr();
        if (id == "1")
            hidden = hasPerm(o["deny"], P::VIEW_CHANNEL);
        if (id == "21")
            mine = view;
        if (id == "50")
            staff = view;
    }
    // private: only them and the staff
    CHECK(hidden && mine && staff);
    CHECK(contains(pressErr(r, "21", "vg:ticket:open"), "already have an open ticket"));
    CHECK(contains(errOf([&] { e.modules.closeTicket("1", cid, "bob", who(r, "22")); }), "Only staff"));
    CHECK(contains(pressErr(r, "21", "vg:ticket:claim", cid), "Only staff"));
    press(r, "11", "vg:ticket:claim", cid);
    CHECK(contains(e.modules.ticketAdd("1", cid, "22", who(r, "11")), "Added"));
    CHECK(contains(errOf([&] { e.modules.ticketAdd("1", "100", "22", who(r, "11")); }),
                   "inside an open ticket"));
    r.post("21", "I need help with my role", cid);
    e.modules.closeTicket("1", cid, "modguy", who(r, "11"));
    for (auto& c : r.d.guilds["1"].channels)
        CHECK(c["id"].asStr() != cid);
    row = e.modules.tickets("1").at(0);
    CHECK(!row["open"].asBool());
    std::string body;
    CHECK(readFile(row["file"].asStr(), body));
    CHECK(contains(body, "I need help with my role"));
    CHECK(contains(cards(r, "101"), "Ticket #1 closed"));
    CHECK(contains(errOf([&] { e.modules.closeTicket("1", cid, "modguy"); }), "not an open ticket"));
    // a ticket channel deleted by hand counts as closed
    press(r, "21", "vg:ticket:open");
    row = e.modules.tickets("1").at(0);
    CHECK_EQ(row["no"].asInt(), 2LL);
    e.dispatch("CHANNEL_DELETE", ev(jobj({{"id", row["channel"]}, {"name", "ticket-0002"}, {"type", 0}})));
    CHECK(!e.modules.tickets("1").at(0)["open"].asBool());
}

TEST(modules_verify_and_selfroles_never_hand_out_power) {
    Rig r;
    r.d.addRole("1", "71", "Artist", 1, "0");
    r.ready();
    Engine& e = r.E();
    setMod(r, "verify", jobj({{"role", "50"}}));
    CHECK(contains(errOf([&] { e.modules.postPanel("1", "verify", "100", "x"); }), "moderator powers"));
    CHECK(contains(pressErr(r, "22", "vg:verify"), "moderator powers"));
    setMod(r, "verify", jobj({{"role", "71"}}));
    e.modules.postPanel("1", "verify", "100", "x");
    CHECK(contains(press(r, "22", "vg:verify"), "welcome"));
    CHECK_EQ(r.member("22")["roles"].size(), (size_t)2);
    CHECK(contains(press(r, "22", "vg:verify"), "already"));
    std::string young = snow(3600);
    r.d.addMember("1", young, "young");
    e.ensureGuild("1", true);
    setMod(r, "verify", jobj({{"role", "71"}, {"min_age", 7}}));
    CHECK(contains(pressErr(r, young, "vg:verify"), "too new"));
    setMod(r, "selfroles",
           jobj({{"items", jarr({jobj({{"role", "71"}, {"label", "I draw"}}), jobj({{"role", "71"}})})}}));
    e.modules.postPanel("1", "selfroles", "101", "x");
    Json p = r.sentTo("101").back();
    CHECK_EQ(p["components"].at(0)["components"].size(), (size_t)1);
    CHECK(contains(p.dump(), "I draw"));
    CHECK(contains(press(r, "21", "vg:role:71"), "You now have"));
    CHECK(contains(press(r, "21", "vg:role:71"), "Took"));
    // a forged button gets nobody a mod role
    CHECK(contains(pressErr(r, "21", "vg:role:50"), "isn't on offer"));
    CHECK(contains(pressErr(r, "21", "vg:nonsense"), "not available"));
}

TEST(modules_reports_suggestions_tags) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    Json bob = r.member("22")["user"];
    auto report = [&](const Json& m) {
        return e.modules.report("1", who(r, "21"), bob, "rude", "100", m);
    };
    CHECK(contains(errOf([&] { report(Json()); }), "not switched on"));
    setMod(r, "reports", jobj({{"channel", "101"}, {"ping", "50"}}));
    Json m = r.post("22", "nasty words");
    CHECK(contains(report(m), "Thank you"));
    Json card = r.sentTo("101").back();
    CHECK(contains(card.dump(), "nasty words"));
    CHECK(contains(card["content"].asStr(), "<@&50>"));
    CHECK(contains(errOf([&] { e.modules.report("1", who(r, "21"), r.member("21")["user"], "x", "100"); }),
                   "yourself"));
    std::string del = "vg:report:delete:100:" + m["id"].asStr(), to = "vg:report:timeout:22";
    Json it = click(r, "21", del, "101");
    it["message"] = card;
    // members can't press staff buttons
    CHECK(contains(errOf([&] { e.modules.button(it, del); }), "permission"));
    CHECK_EQ(r.historySize("100"), (size_t)1);
    it = click(r, "11", del, "101");
    it["message"] = card;
    e.modules.button(it, del);
    CHECK_EQ(r.historySize("100"), (size_t)0);
    it = click(r, "11", to, "101");
    it["message"] = card;
    e.modules.button(it, to);
    CHECK(r.member("22")["communication_disabled_until"].isStr());
    for (int i = 0; i < 4; i++)
        report(Json());
    CHECK(contains(errOf([&] { report(Json()); }), "a lot of reports"));
    setMod(r, "suggestions", jobj({{"channel", "101"}}));
    e.modules.suggest("1", who(r, "21"), "more cats @everyone");
    CHECK_EQ(r.d.reactions.size(), (size_t)2);
    CHECK_EQ(r.sentTo("101").back()["allowed_mentions"]["parse"].size(), (size_t)0);
    setMod(r, "tags", jobj({{"items", jarr({jobj({{"name", "Rules"}, {"text", "Be nice."}})})}}));
    CHECK_EQ(e.modules.tag("1", " rules "), "Be nice.");
    CHECK(contains(errOf([&] { e.modules.tag("1", "nope"); }), "Rules"));
}

TEST(modules_rolekeep_names_watch_autoreply) {
    Rig r;
    r.d.addRole("1", "71", "Muted", 1, "0");
    r.d.addMember("1", "31", "sneaky", {"71", "50", "90"});
    r.ready();
    Engine& e = r.E();
    setMod(r, "rolekeep", Json::object());
    knowEveryone(r);
    leave(r, "31");
    r.d.addMember("1", "31", "sneaky");
    e.dispatch("GUILD_MEMBER_ADD", ev(r.member("31")));
    Json roles = r.member("31")["roles"];
    // Muted comes back; the mod role and the bot's role do not
    CHECK_EQ(roles.size(), (size_t)1);
    CHECK_EQ(roles.at(0).asStr(), "71");
    setMod(r, "names", jobj({{"words", "darn"}, {"replace", "Nice name"}}));
    r.d.addMember("1", "32", "!!hoister");
    r.d.addMember("1", "33", "xdarnx");
    r.d.addMember("1", "34", "[TAG] fine");
    for (const char* u : {"32", "33", "34"})
        e.dispatch("GUILD_MEMBER_ADD", ev(r.member(u)));
    CHECK_EQ(r.member("32")["nick"].asStr(), "hoister");
    CHECK_EQ(r.member("33")["nick"].asStr(), "Nice name");
    CHECK(r.member("34")["nick"].isNull());
    CHECK(contains(errOf([&] { e.modules.watch("1", "21", "x", true, "modguy"); }), "watchlist channel"));
    setMod(r, "watch", jobj({{"channel", "101"}}));
    e.modules.watch("1", "21", "ban evader?", true, "modguy");
    e.dispatch("MESSAGE_CREATE", r.post("21", "hi there"));
    e.dispatch("MESSAGE_CREATE", r.post("22", "not me"));
    std::string log = cards(r, "101");
    CHECK(contains(log, "hi there"));
    CHECK(contains(log, "ban evader?"));
    CHECK(!contains(log, "not me"));
    e.modules.watch("1", "21", "", false, "modguy");
    CHECK(contains(errOf([&] { e.modules.watch("1", "21", "", false, "modguy"); }), "not on the watchlist"));
    setMod(r, "autoreply",
           jobj({{"cooldown", 60},
                 {"items",
                  jarr({jobj({{"trigger", "how do i join"},
                              {"match", "contains"},
                              {"reply", "Hi {mention}, see the rules in {server}"}}),
                        jobj({{"trigger", "!ip"}, {"match", "is exactly"}, {"reply", "play.example"}})})}}));
    size_t n = r.sentTo("100").size();
    for (const char* t : {"Hey, HOW DO I JOIN?", "how do i join", "what is !ip"})
        e.dispatch("MESSAGE_CREATE", r.post("22", t));
    auto out = r.sentTo("100");
    CHECK_EQ(out.size(), n + 1);
    CHECK_EQ(out.back()["content"].asStr(), "Hi <@22>, see the rules in Test Server");
}

TEST(modules_schedule_sticky_autoclean) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    setMod(
        r, "schedule",
        jobj({{"items", jarr({jobj({{"channel", "100"}, {"every", "1h"}, {"text", "Read the rules"}})})}}));
    e.modules.tick();
    CHECK_EQ(r.sentTo("100").size(), (size_t)0);
    Json st = e.store.getGs("1", "schedule_next");
    CHECK_EQ(st.size(), (size_t)1);
    for (const auto& k : std::vector<std::string>(st.keys()))
        st[k] = nowSec() - 9999999;
    // the program was off for months: still only one message
    e.store.setGs("1", "schedule_next", st);
    e.modules.tick();
    e.modules.tick();
    CHECK_EQ(r.sentTo("100").size(), (size_t)1);
    setMod(r, "sticky", jobj({{"items", jarr({jobj({{"channel", "101"}, {"text", "No spam here"}})})}}));
    e.modules.tick();
    e.modules.tick();
    CHECK_EQ(r.sentTo("101").size(), (size_t)1);
    e.dispatch("MESSAGE_CREATE", r.post("21", "hello", "101"));
    e.modules.tick();
    CHECK_EQ(r.sentTo("101").size(), (size_t)2);
    // the old copy is gone, the new one is last
    {
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        auto& v = r.d.messages["101"];
        CHECK_EQ(v.size(), (size_t)2);
        CHECK_EQ(v.back()["content"].asStr(), "No spam here");
    }
    Rig q;
    q.ready();
    setMod(q, "autoclean", jobj({{"items", jarr({jobj({{"channel", "100"}, {"age", "1h"}})})}}));
    {
        std::lock_guard<std::recursive_mutex> l(q.d.mu);
        auto& v = q.d.messages["100"];
        for (double age : {9000.0, 8000.0, 7000.0, 60.0})
            v.push_back(q.msg("21", "old", "100", snow(age)));
        v[0]["pinned"] = true;
    }
    // the pinned one and the new one stay
    q.E().modules.tick();
    CHECK_EQ(q.historySize("100"), (size_t)2);
}

TEST(modules_bulk_actions) {
    Rig r;
    for (int i = 0; i < 5; i++)
        r.d.addMember("1", std::to_string(400 + i), "raider" + std::to_string(i));
    r.ready();
    Engine& e = r.E();
    auto mass = [&](const char* ids) {
        return e.modules.massBan("1", ids, "raid", 1, "modguy");
    };
    Json x = mass("400, 401\n400 <@402> 23 10 900");
    CHECK_EQ(x["banned"].size(), (size_t)3);
    CHECK_EQ(x["skipped"].size(), (size_t)3);
    CHECK(r.banned("402"));
    CHECK(!r.banned("23"));
    CHECK_EQ(e.store.caseCount("1"), (size_t)3);
    CHECK_EQ(r.d.count("POST /guilds/1/bulk-ban"), 1);
    // no Manage Server: one by one
    r.d.guilds["1"].botMayBulkBan = false;
    CHECK_EQ(mass("403")["banned"].size(), (size_t)1);
    CHECK(r.banned("403"));
    CHECK(contains(errOf([&] { mass("nobody"); }), "Paste the user IDs"));
    {
        std::lock_guard<std::recursive_mutex> l(r.d.mu);
        r.d.guilds["1"].members["404"]["joined_at"] = isoUtc(nowSec() - 60);
    }
    CHECK_EQ(e.modules.recentJoins("1", 10, 0)["rows"].size(), (size_t)1);
    CHECK_EQ(e.modules.recentJoins("1", 10, 1)["rows"].size(), (size_t)0);
    CHECK_EQ(e.modules.cleanJoins("1", 10, 0, "kick", "", "modguy")["done"].asInt(), 1LL);
    CHECK(r.member("404").isNull());
    CHECK(!r.member("21").isNull());
    CHECK(contains(errOf([&] { e.modules.cleanJoins("1", 10, 0, "nuke", "", "x"); }), "kick or ban"));
    auto voice = [&](const char* what, const char* ch) {
        return e.modules.voice("1", "21", what, ch, "m")["text"].asStr();
    };
    CHECK(contains(errOf([&] { voice("mute", ""); }), "not in a voice channel"));
    r.d.inVoice.insert("21");
    voice("mute", "");
    CHECK(r.member("21")["mute"].asBool());
    CHECK(contains(errOf([&] { voice("move", "100"); }), "voice channel"));
    CHECK(contains(voice("move", "102"), "Voice"));
    Json in = e.modules.insights("1", 7);
    CHECK_EQ(in["total"].asInt(), 5LL);
    CHECK_EQ(in["per_day"].size(), (size_t)7);
    CHECK_EQ(in["per_day"].at(6)["n"].asInt(), 5LL);
    CHECK_EQ(in["mods"].at(0)["ban"].asInt(), 4LL);
}

TEST(modules_actions_the_window_uses) {
    Rig r;
    r.ready();
    auto call = [&](const char* n, Json p) {
        p["gid"] = "1";
        return r.E().invoke(n, p);
    };
    CHECK(contains(
        errOf([&] { call("moduleSet", jobj({{"id", "reports"}, {"cfg", jobj({{"enabled", true}})}})); }),
        "fill in"));
    CHECK(contains(errOf([&] { call("moduleSet", jobj({{"id", "zzz"}, {"cfg", Json::object()}})); }),
                   "nknown"));
    CHECK(call("moduleSet",
               jobj({{"id", "reports"}, {"cfg", jobj({{"enabled", true}, {"channel", "101"}})}}))["enabled"]
              .asBool());
    Json g = call("moduleGet", jobj({{"ids", jarr({"reports", "tags"})}}));
    CHECK_EQ(g["settings"]["reports"]["channel"].asStr(), "101");
    CHECK(!g["settings"]["tags"]["enabled"].asBool());
    CHECK_EQ(call("guildInfo", Json::object())["voice"].size(), (size_t)1);
    CHECK_EQ(call("guildInfo", Json::object())["categories"].size(), (size_t)1);
    call("moduleSet", jobj({{"id", "tickets"}, {"cfg", jobj({{"enabled", true}, {"staff", "50"}})}}));
    press(r, "21", "vg:ticket:open");
    Json t = call("tickets", Json::object())["rows"].at(0);
    call("ticketClose", jobj({{"channelId", t["channel"]}}));
    CHECK(contains(call("ticketText", jobj({{"no", t["no"]}}))["body"].asStr(), "Ticket #1"));
    CHECK(call("massBan", jobj({{"ids", "22"}, {"reason", "x"}, {"deleteDays", 0}}))["ok"].asBool());
    CHECK_EQ(call("insights", jobj({{"days", 30}}))["total"].asInt(), 1LL);
    CHECK_EQ(call("recentJoins", jobj({{"minutes", 5}, {"maxAge", 0}}))["rows"].size(), (size_t)0);
}

TEST(automod_v12_rules_and_edits) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    auto send = [&](const std::string& t) {
        Json m = r.post("21", t);
        size_t n = r.historySize("100");
        e.dispatch("MESSAGE_CREATE", m);
        return r.historySize("100") < n;
    };
    r.setAutomod(jobj({{"spam_on", false},
                       {"dupes_on", false},
                       {"timeout_after", 0},
                       {"badwords", "scam*"},
                       {"links_on", false},
                       {"masked_on", true},
                       {"emoji_on", true},
                       {"emoji_max", 3},
                       {"lines_on", true},
                       {"lines_max", 5},
                       {"spoilers_on", true},
                       {"spoilers_max", 2},
                       {"zalgo_on", true},
                       {"files_on", true}}));
    CHECK(send("free nitro https://dlscord-gift.com/x"));
    CHECK(!send("https://discord.com/channels/1/2"));
    CHECK(!send("https://steamcommunity.com/id/x"));
    CHECK(send("such a scammer"));
    CHECK(!send("a normal message"));
    CHECK(send("[https://discord.com](https://evil.example/x)"));
    CHECK(send("<:aa:1><:bb:2><:cc:3><:dd:4>"));
    CHECK(!send("nice \xF0\x9F\x98\x80"));
    CHECK(send("a\nb\nc\nd\ne\nf\ng"));
    CHECK(!send("a\nb"));
    CHECK(send("||a|| ||b|| ||c|| ||d||"));
    CHECK(!send("||a||"));
    std::string z;
    for (int i = 0; i < 12; i++) {
        z += "a";
        for (int k = 0; k < 6; k++)
            z += "\xCC\x8D";
    }
    CHECK(send(z));
    CHECK(!send("caf\xC3\xA9 d\xC3\xA9j\xC3\xA0 vu"));
    Json f = r.post("21", "look");
    f["attachments"] = jarr({jobj({{"filename", "Setup.EXE"}, {"url", "u"}, {"id", "1"}})});
    size_t n = r.historySize("100");
    e.dispatch("MESSAGE_CREATE", f);
    CHECK_EQ(r.historySize("100"), n - 1);
    // editing a clean message into a bad one no longer works
    Json m = r.post("21", "innocent");
    e.dispatch("MESSAGE_CREATE", m);
    n = r.historySize("100");
    m["content"] = "you scammer";
    m["edited_timestamp"] = isoUtc();
    e.dispatch("MESSAGE_UPDATE", m);
    CHECK_EQ(r.historySize("100"), n - 1);
}

TEST(lockdown_and_raid_survive_a_restart) {
    Rig r;
    r.ready();
    auto rules = [&]() -> const Json& {
        return r.d.guilds["1"].channels[0]["permission_overwrites"];
    };
    r.d.guilds["1"].channels[0]["permission_overwrites"] =
        jarr({jobj({{"id", "1"}, {"type", 0}, {"allow", "2048"}, {"deny", "0"}})});
    r.E().ensureGuild("1", true);
    // unlocking puts back exactly what was there
    r.E().mod.lockChannel("1", "100", true, "x");
    r.E().mod.lockChannel("1", "100", false, "x");
    CHECK(hasPerm(rules().at(0)["allow"], P::SEND_MESSAGES));
    r.E().mod.lockdown("1", true, "x");
    CHECK(hasPerm(rules().at(0)["deny"], P::SEND_MESSAGES));
    r.E().raid.start("1", 10, "test", false, "x");
    r.e.reset();
    EngineOptions o;
    o.threads = false;
    r.e.reset(new Engine(&r.d, &r.cfg, r.td.path, o));
    r.e->api.sleeper = [](double) {
    };
    r.ready();
    CHECK(r.E().raid.active("1"));
    r.E().raid.end("1", "x", "x");
    r.E().mod.lockdown("1", false, "x");
    CHECK_EQ(rules().size(), (size_t)1);
    CHECK(hasPerm(rules().at(0)["allow"], P::SEND_MESSAGES));
    CHECK(!hasPerm(rules().at(0)["deny"], P::SEND_MESSAGES));
}

// Streamer Mode
TEST(streamer_links_are_checked) {
    using namespace streamer;
    CHECK_EQ(cleanUrl(" twitch.tv/alice "), "https://twitch.tv/alice");
    CHECK_EQ(cleanUrl("HTTPS://YouTube.com/@alice"), "https://YouTube.com/@alice");
    CHECK_EQ(cleanUrl("http://my.example.com:8080/a?b=c#d"), "http://my.example.com:8080/a?b=c#d");
    for (const char* bad :
         {"", "hello", "javascript:alert(1)", "ftp://a.example.com", "https://", "https://.com",
          "https://a b.com", "https://twitch.tv@evil.example.com/x", "https://a.example.com:x",
          "https://a..com", "file:///C:/x", "https://a.example.com/<b>"})
        CHECK_EQ(cleanUrl(bad), "");
    CHECK_EQ(cleanUrl("https://a.example.com/" + std::string(600, 'x')), "");
    CHECK_EQ(siteOf("https://m.twitch.tv/a").name, "Twitch");
    // looks like Twitch, isn't
    CHECK_EQ(siteOf("https://nottwitch.tv/a").name, "");
    CHECK(contains(picture("https://www.twitch.tv/Alice_1"), "live_user_alice_1-"));
    CHECK_EQ(picture("https://twitch.tv/alice/videos"), "");
    CHECK(contains(picture("https://www.youtube.com/watch?v=dQw4w9WgXcQ&t=3"), "/dQw4w9WgXcQ/"));
    CHECK(contains(picture("https://youtube.com/live/dQw4w9WgXcQ?si=x"), "/dQw4w9WgXcQ/"));
    CHECK_EQ(picture("https://youtube.com/@alice"), "");
    CHECK_EQ(lasted(5), "1m");
    CHECK_EQ(lasted(4800), "1h 20m");
}

static Json streamCfg() {
    return jobj({{"url", "twitch.tv/alice"},
                 {"channel", "100"},
                 {"name", "Alice"},
                 {"title", "Speedruns"},
                 {"game", "Chess"},
                 {"ping", "70"},
                 {"items", jarr({jobj({{"name", "Shop"}, {"url", "shop.example.com"}}),
                                 jobj({{"name", "Videos"}, {"url", "youtube.com/@alice"}})})}});
}

TEST(streamer_live_post_and_end) {
    Rig r;
    Modules& m = r.E().modules;
    r.E().ensureGuild("1");
    CHECK(contains(errOf([&] { m.goLive("1", "", "", "me"); }), "switched off"));
    setMod(r, "streamer", streamCfg());
    CHECK(contains(errOf([&] { m.endLive("1", "me"); }), "not live"));
    m.goLive("1", "", "", "me");
    auto s = r.sentTo("100");
    CHECK_EQ(s.size(), (size_t)1);
    CHECK(startsWith(s[0]["content"].asStr(), "<@&70> "));
    // only the chosen role is pinged
    CHECK_EQ(s[0]["allowed_mentions"].dump(),
             jobj({{"parse", Json::array()}, {"roles", jarr({"70"})}}).dump());
    const Json& e = s[0]["embeds"].at(0);
    CHECK_EQ(e["title"].asStr(), "Speedruns");
    CHECK_EQ(e["url"].asStr(), "https://twitch.tv/alice");
    CHECK(contains(e["image"]["url"].asStr(), "live_user_alice"));
    CHECK_EQ(s[0]["components"].at(0)["components"].at(0)["url"].asStr(), "https://twitch.tv/alice");
    CHECK(m.live("1")["live"].asBool());
    // pressed twice
    CHECK(contains(errOf([&] { m.goLive("1", "", "", "me"); }), "already posted"));
    CHECK_EQ(r.sentTo("100").size(), (size_t)1);
    m.endLive("1", "me");
    CHECK(!m.live("1")["live"].asBool());
    s = r.sentTo("100");
    CHECK_EQ(s.size(), (size_t)1);
    // another title for one stream only
    m.goLive("1", "Just chatting", "", "me");
    CHECK_EQ(r.sentTo("100").back()["embeds"].at(0)["title"].asStr(), "Just chatting");
    CHECK_EQ(m.cfg("1", "streamer")["title"].asStr(), "Speedruns");
}

TEST(streamer_links_card_and_single_link) {
    Rig r;
    Modules& m = r.E().modules;
    r.E().ensureGuild("1");
    setMod(r, "streamer", streamCfg());
    m.postPanel("1", "streamer", "101", "me");
    Json p = r.sentTo("101").back();
    CHECK_EQ(p["components"].at(0)["components"].size(), (size_t)2);
    CHECK_EQ(p["components"].at(0)["components"].at(0)["url"].asStr(), "https://shop.example.com");
    m.postLink("1", "101", "youtu.be/dQw4w9WgXcQ", "@everyone New video", "", "me");
    p = r.sentTo("101").back();
    CHECK_EQ(p["allowed_mentions"].dump(), jobj({{"parse", Json::array()}}).dump());
    CHECK_EQ(p["embeds"].at(0)["title"].asStr(), "@everyone New video");
    CHECK(contains(errOf([&] { m.postLink("1", "101", "javascript:alert(1)", "", "", "me"); }),
                   "is not a link"));
    // @everyone only when it is switched on
    Json c = streamCfg();
    c["everyone"] = true;
    setMod(r, "streamer", c);
    m.goLive("1", "", "", "me");
    CHECK_EQ(r.sentTo("100").back()["allowed_mentions"].dump(), jobj({{"parse", jarr({"everyone"})}}).dump());
}
