// Levels, giveaways, polls and voice rooms, and what the music commands answer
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

/// one interaction; returns the answer's body
static Json send(Rig& r, const std::string& uid, int type, const Json& data,
                 const std::string& message = "") {
    static int n = 0;
    n++;
    Json it = jobj({{"id", "f" + std::to_string(n)},
                    {"token", "ft" + std::to_string(n)},
                    {"application_id", "5"},
                    {"type", type},
                    {"guild_id", "1"},
                    {"channel_id", "100"},
                    {"member", who(r, uid)},
                    {"data", data}});
    if (!message.empty())
        it["message"] = jobj({{"id", message}});
    r.E().dispatch("INTERACTION_CREATE", it);
    Json b = r.lastReply()["body"];
    return b["data"].isObj() ? b["data"] : b;
}

static Json slash(Rig& r, const std::string& uid, const std::string& name,
                  const std::vector<std::pair<std::string, Json>>& opts = {}) {
    Json o = Json::array();
    for (auto& kv : opts)
        o.push(jobj({{"name", kv.first}, {"value", kv.second}}));
    return send(r, uid, 2, jobj({{"name", name}, {"options", o}}));
}

static std::string press(Rig& r, const std::string& uid, const std::string& id, const std::string& message) {
    return send(r, uid, 3, jobj({{"custom_id", id}, {"component_type", 2}}), message)["content"].asStr();
}

/// somebody joins, moves or leaves a voice channel
static void voice(Rig& r, const std::string& uid, const std::string& cid) {
    r.E().dispatch("VOICE_STATE_UPDATE", jobj({{"guild_id", "1"},
                                               {"user_id", uid},
                                               {"channel_id", cid.empty() ? Json() : Json(cid)},
                                               {"member", r.member(uid)}}));
}

TEST(levels_points_roles_and_leaderboard) {
    CHECK_EQ(Community::xpFor(0), 0LL);
    CHECK_EQ(Community::xpFor(1), 100LL);
    CHECK_EQ(Community::xpFor(2), 255LL);
    CHECK_EQ(Community::levelAt(99), 0LL);
    CHECK_EQ(Community::levelAt(100), 1LL);
    CHECK_EQ(Community::levelAt(254), 1LL);
    CHECK_EQ(Community::levelAt(255), 2LL);

    Rig r;
    r.ready();
    Engine& e = r.E();
    // off: nobody gets anything
    e.community.onMessage(r.msg("21", "hi"));
    CHECK(!e.community.leaderboard("1", 10).size());
    CHECK(contains(slash(r, "21", "rank")["content"].asStr(), "not switched on"));

    setMod(r, "levels",
           jobj({{"points", 100},
                 {"wait", 5},
                 {"ignore", "#modlog"},
                 {"items", jarr({jobj({{"level", 1}, {"role", "50"}})})}}));
    e.community.onMessage(r.msg("21", "hi", "101"));
    CHECK(!e.community.rank("1", "21").isObj());
    // 100 points, give or take a quarter
    e.community.onMessage(r.msg("21", "hi"));
    long long xp = e.community.rank("1", "21")["xp"].asInt();
    CHECK(xp >= 75 && xp <= 125);
    // too soon
    e.community.onMessage(r.msg("21", "hi again"));
    CHECK_EQ(e.community.rank("1", "21")["xp"].asInt(), xp);
    // bots don't play
    Json bot = r.msg("22", "beep");
    bot["author"]["bot"] = true;
    e.community.onMessage(bot);
    CHECK(!e.community.rank("1", "22").isObj());

    // saved, and there again after a restart
    e.community.save();
    {
        Json f = jobj({{"1", jobj({{"21", jarr({95, "alice"})}, {"22", jarr({5000, "bob"})}})}});
        atomicWrite(pathJoin(e.store.dir, "levels.json"), f.dump());
    }
    Community again(e);
    CHECK_EQ(again.rank("1", "21")["rank"].asInt(), 2LL);
    CHECK_EQ(again.leaderboard("1", 10).at(0)["name"].asStr(), std::string("bob"));
    size_t before = r.sentTo("100").size();
    again.onMessage(r.msg("21", "level up"));
    CHECK_EQ(again.rank("1", "21")["level"].asInt(), 1LL);
    CHECK_EQ(r.sentTo("100").size(), before + 1);
    CHECK(contains(r.sentTo("100").back()["content"].asStr(), "<@21>, you reached level 1"));
    CHECK(contains(r.member("21")["roles"].dump(), "\"50\""));
    again.resetLevels("1", "22");
    CHECK_EQ(again.leaderboard("1", 10).size(), (size_t)1);
    again.resetLevels("1");
    CHECK(!Community(e).leaderboard("1", 10).size());

    Json card = slash(r, "21", "rank");
    CHECK(contains(card["embeds"].dump(), "Level "));
    // everybody may see it
    CHECK_EQ(card["flags"].asInt(-1), 0LL);
    CHECK(contains(slash(r, "21", "leaderboard")["embeds"].dump(), "<@21>"));
}

TEST(giveaway_from_start_to_winner) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    CHECK(contains(slash(r, "21", "giveaway", {{"prize", "Nitro"}, {"duration", "1h"}})["content"].asStr(),
                   "permission"));
    CHECK(contains(slash(r, "10", "giveaway", {{"prize", "Nitro"}, {"duration", "soon"}})["content"].asStr(),
                   "Write the time"));
    CHECK(contains(slash(r, "10", "giveaway", {{"prize", "Nitro"}, {"duration", "1h"}})["content"].asStr(),
                   "is on"));
    Json post = r.sentTo("100").back();
    CHECK(contains(post.dump(), "vg:give"));
    std::string id = e.community.giveaways("1").at(0)["id"].asStr();
    CHECK(!id.empty());

    CHECK(contains(press(r, "21", "vg:give", id), "You're in"));
    CHECK(contains(press(r, "22", "vg:give", id), "You're in"));
    CHECK(contains(press(r, "22", "vg:give", id), "You're out"));
    CHECK_EQ(e.community.giveaways("1").at(0)["entries"].size(), (size_t)1);
    // not over yet
    e.community.tick();
    CHECK(!e.community.giveaways("1").at(0)["done"].asBool());

    CHECK(contains(slash(r, "10", "giveaway-end")["content"].asStr(), "is over"));
    Json g = e.community.giveaways("1").at(0);
    CHECK(g["done"].asBool());
    CHECK_EQ(g["won"].at(0).asStr(), std::string("21"));
    CHECK(contains(r.sentTo("100").back()["content"].asStr(), "Congratulations <@21>"));
    CHECK(contains(press(r, "22", "vg:give", id), "over"));
    // the only one who took part has won already
    CHECK(contains(slash(r, "10", "giveaway-reroll")["content"].asStr(), "won already"));
    CHECK(contains(slash(r, "10", "giveaway-end")["content"].asStr(), "No giveaway"));
}

TEST(giveaway_ends_by_itself_and_draws_fairly) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    e.community.startGiveaway("1", "100", "Game key", 3600, 2, "70", "owner");
    std::string id = e.community.giveaways("1").at(0)["id"].asStr();
    // only for the role "Member"
    CHECK(contains(press(r, "23", "vg:give", id), "only for people"));
    press(r, "21", "vg:give", id);
    press(r, "22", "vg:give", id);
    Json all = e.store.getGs("1", "giveaways");
    // somebody left the server in the meantime
    all.arrMut()[0]["entries"].push("999");
    all.arrMut()[0]["ends"] = (long long)nowSec() - 1;
    e.store.setGs("1", "giveaways", all);
    e.community.tick();
    Json g = e.community.giveaways("1").at(0);
    CHECK(g["done"].asBool());
    CHECK_EQ(g["won"].size(), (size_t)2);
    CHECK(!contains(g["won"].dump(), "999"));
    size_t posts = r.sentTo("100").size();
    e.community.tick();
    CHECK_EQ(r.sentTo("100").size(), posts);

    e.community.startGiveaway("1", "100", "Nothing", 3600, 1, "", "owner");
    e.community.endGiveaway("1", "100", "", "owner");
    CHECK(contains(r.sentTo("100").back()["content"].asStr(), "no entries"));
    CHECK(!errOf([&] { e.community.startGiveaway("1", "100", " ", 3600, 1, "", "x"); }).empty());
    CHECK(!errOf([&] { e.community.startGiveaway("1", "100", "x", 5, 1, "", "x"); }).empty());
    CHECK(!errOf([&] { e.community.startGiveaway("1", "100", "x", 3600, 0, "", "x"); }).empty());
}

TEST(poll_is_a_real_discord_poll) {
    Rig r;
    r.ready();
    CHECK(contains(
        slash(r, "11", "poll", {{"question", "Pizza?"}, {"answers", "Yes, No , "}})["content"].asStr(),
        "poll is up"));
    Json p = r.sentTo("100").back()["poll"];
    CHECK_EQ(p["question"]["text"].asStr(), std::string("Pizza?"));
    CHECK_EQ(p["answers"].size(), (size_t)2);
    CHECK_EQ(p["answers"].at(1)["poll_media"]["text"].asStr(), std::string("No"));
    CHECK_EQ(p["duration"].asInt(), 24LL);
    auto bad = [&](const std::string& q, const std::string& a) {
        return !errOf([&] { r.E().community.poll("1", "100", q, a, 24, false, "x"); }).empty();
    };
    CHECK(bad("", "a,b"));
    CHECK(bad("Q", "only one"));
    CHECK(bad("Q", "1,2,3,4,5,6,7,8,9,10,11"));
    CHECK(bad("Q", "ok," + std::string(56, 'x')));
    // one per line: a comma belongs to the answer
    r.E().community.poll("1", "100", "Q", "Yes, please\nNo\n", 9999, true, "x");
    p = r.sentTo("100").back()["poll"];
    CHECK_EQ(p["answers"].at(0)["poll_media"]["text"].asStr(), std::string("Yes, please"));
    CHECK_EQ(p["duration"].asInt(), 768LL);
}

TEST(voice_rooms_open_and_close) {
    Rig r;
    r.d.addChannel("1", "110", "Join to create", 2, "103");
    r.ready();
    Engine& e = r.E();
    // Discord has told us who is in voice
    Json g = r.d.guilds["1"].channels.empty()
                 ? Json()
                 : jobj({{"id", "1"}, {"name", "Test Server"}, {"owner_id", "10"}});
    g["voice_states"] = Json::array();
    g["channels"] = Json::array();
    for (auto& c : r.d.guilds["1"].channels)
        g["channels"].push(c);
    g["members"] = Json::array();
    for (auto& kv : r.d.guilds["1"].members)
        g["members"].push(kv.second);
    e.dispatch("GUILD_CREATE", g);
    setMod(r, "rooms", jobj({{"lobby", "110"}, {"name", "{user}'s place"}, {"limit", 4}}));

    size_t before = r.d.guilds["1"].channels.size();
    // an ordinary channel does nothing
    voice(r, "21", "102");
    CHECK_EQ(r.d.guilds["1"].channels.size(), before);
    voice(r, "22", "110");
    CHECK_EQ(r.d.guilds["1"].channels.size(), before + 1);
    Json room = r.d.guilds["1"].channels.back();
    std::string id = room["id"].text();
    CHECK_EQ(room["name"].asStr(), std::string("Bobby's place"));
    CHECK_EQ(room["parent_id"].asStr(), std::string("103"));
    CHECK_EQ(room["user_limit"].asInt(), 4LL);
    CHECK(contains(room["permission_overwrites"].dump(), "\"22\""));
    CHECK(e.community.isRoom(id));
    // he arrives, and stays
    voice(r, "22", id);
    e.community.tick();
    CHECK(e.cache.channel("1", id).isObj());
    // a restart in between: the room is still known
    Community again(e);
    voice(r, "22", "");
    again.tick();
    CHECK(r.d.saw("DELETE /channels/" + id));
    CHECK(!e.store.getGs("1", "rooms.open").size());
    CHECK(!r.d.saw("DELETE /channels/110") && !r.d.saw("DELETE /channels/102"));

    // in and out all the time: three rooms a minute are enough
    before = r.d.guilds["1"].channels.size();
    for (int i = 0; i < 6; i++) {
        voice(r, "21", "110");
        voice(r, "21", "");
    }
    CHECK_EQ(r.d.guilds["1"].channels.size(), before + 3);
}

TEST(music_commands_check_who_is_asking) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    makeDirs(r.td.file("music"));
    atomicWrite(pathJoin(r.td.file("music"), "My Song.mp3"), "x");
    e.music.setFolder(r.td.file("music"));

    CHECK(contains(slash(r, "21", "play", {{"song", "my song"}})["content"].asStr(), "not switched on"));
    CHECK(!send(r, "21", 4,
                jobj({{"name", "play"},
                      {"options",
                       jarr({jobj({{"name", "song"}, {"value", "m"}, {"focused", true}})})}}))["choices"]
               .size());
    setMod(r, "music", jobj({{"control", "moderators"}, {"choose", "DJ role"}, {"dj", "70"}}));
    Json list =
        send(r, "21", 4,
             jobj({{"name", "play"},
                   {"options", jarr({jobj({{"name", "song"}, {"value", "my"}, {"focused", true}})})}}));
    CHECK_EQ(r.lastReply()["body"]["type"].asInt(), 8LL);
    CHECK_EQ(list["choices"].at(0)["name"].asStr(), std::string("My Song"));

    // not in a voice channel; not a DJ
    CHECK(contains(slash(r, "21", "play", {{"song", "my song"}})["content"].asStr(), "Join a voice channel"));
    CHECK(contains(slash(r, "23", "play", {{"song", "my song"}})["content"].asStr(), "<@&70>"));
    CHECK(contains(slash(r, "23", "skip")["content"].asStr(), "<@&70>"));
    voice(r, "21", "102");
    CHECK(contains(slash(r, "21", "play", {{"song", "my song"}})["content"].asStr(), "Start the bot first"));
    CHECK(contains(slash(r, "21", "skip")["content"].asStr(), "Nothing is playing"));
    Json said = slash(r, "21", "volume", {{"percent", 30}});
    CHECK(contains(said["content"].asStr(), "Volume 30%"));
    CHECK_EQ(said["flags"].asInt(-1), 0LL);
    CHECK_EQ(e.music.state("1")["volume"].asInt(), 30LL);
    CHECK(contains(slash(r, "21", "queue")["embeds"].dump(), "Nothing is playing"));
}

TEST(premium_modules_do_nothing_without_a_key) {
    Rig r;
    r.ready();
    Engine& e = r.E();
    setMod(r, "eventlog", jobj({{"channel", "101"}}));
    setMod(r, "watch",
           jobj({{"channel", "101"}, {"items", jarr({jobj({{"user", "21"}, {"note", "spam"}})})}}));
    for (const char* id : {"antinuke", "music", "levels", "rooms", "streamer"})
        setMod(r, id, Json::object());
    auto busy = [&] {
        size_t before = r.sentTo("101").size();
        e.modules.onMessage(r.msg("21", "hello there"));
        e.modules.onEvent("GUILD_BAN_ADD", jobj({{"guild_id", "1"}, {"user", r.member("22")["user"]}}));
        for (int i = 0; i < 3; i++)
            e.modules.tick();
        return r.sentTo("101").size() - before;
    };
    CHECK(busy() > 0);
    CHECK_EQ(e.state()["unguarded"].size(), (size_t)0);
    r.premium = false;
    // the settings stay, but nothing listens to them
    CHECK(e.modules.cfg("1", "antinuke")["enabled"].asBool());
    for (const char* id : {"antinuke", "eventlog", "watch"})
        CHECK(!e.modules.on("1", id));
    CHECK_EQ(busy(), (size_t)0);
    CHECK_EQ(e.state()["unguarded"].size(), (size_t)1);
    // music, streaming and the fun part are for everybody
    for (const char* id : {"music", "levels", "rooms", "streamer"})
        CHECK(e.modules.on("1", id));
    // from Discord
    for (const char* c : {"rebuild", "modstats"})
        CHECK(contains(slash(r, "10", c)["content"].asStr(), "needs Vanguard Premium"));
    CHECK(contains(slash(r, "10", "watch", {{"member", "22"}, {"reason", "x"}})["content"].asStr(),
                   "Watchlist needs Vanguard Premium"));
    CHECK(contains(slash(r, "10", "massban", {{"ids", "123456789012345678"}})["content"].asStr(),
                   "Bulk Actions needs"));
    CHECK(contains(slash(r, "10", "cleanjoins", {{"action", "kick"}})["content"].asStr(),
                   "Bulk Actions needs"));
    for (const char* c : {"rank", "leaderboard", "queue", "links", "giveaway-end"})
        CHECK(!contains(slash(r, "10", c)["content"].asStr(), "Premium"));
    // taking somebody off the list still works
    CHECK(contains(slash(r, "10", "unwatch", {{"member", "21"}})["content"].asStr(), "No longer watching"));
    std::string help = slash(r, "10", "help")["embeds"].dump();
    CHECK(!contains(help, "/massban") && !contains(help, "/rebuild") && !contains(help, "`/watch`"));
    CHECK(contains(help, "/poll") && contains(help, "/ban") && contains(help, "/play"));
    // from the window
    auto refused = [&](const char* action, Json p) {
        p["gid"] = "1";
        try {
            botInvoke(e, action, p);
        } catch (const UserError& ex) {
            return contains(ex.what(), "needs Vanguard Premium");
        }
        return false;
    };
    CHECK(refused("insights", Json::object()));
    CHECK(refused("guardRebuild", Json::object()));
    CHECK(refused("massBan", jobj({{"ids", "123456789012345678"}})));
    CHECK(refused("moduleSet", jobj({{"id", "antinuke"}, {"cfg", jobj({{"enabled", true}})}})));
    // switching one off is always fine
    CHECK(!refused("moduleSet", jobj({{"id", "antinuke"}, {"cfg", jobj({{"enabled", false}})}})));
    CHECK(!refused("moduleSet", jobj({{"id", "levels"}, {"cfg", jobj({{"enabled", true}})}})));
    const Json all = botInvoke(e, "modules", jobj({{"gid", "1"}}));
    for (const Json& m : all["list"].arr()) {
        CHECK_EQ(m["locked"].asBool(), premium::needs(m["id"].asStr()));
        CHECK(!(m["locked"].asBool() && m["on"].asBool()));
    }
    r.premium = true;
    CHECK(e.modules.on("1", "eventlog"));
}
