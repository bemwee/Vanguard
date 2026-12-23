// Anti-Nuke against a fake Discord: an admin deletes the server, loses their roles, and everything comes
// back - channels, roles, settings and messages.
#include "botrig.h"
using namespace vg;
using namespace rig;

namespace {
/// a server with a category, two text channels and a voice channel in it, and an admin who can delete them
struct Attack : Rig {
    Attack() {
        d.addRole("1", "55", "Admin", 6, "8");
        d.addMember("1", "31", "griefer", {"55", "70"});
        d.addMember("1", "32", "friend", {"55"});
        d.addChannel("1", "200", "COMMUNITY", 4, "", 5);
        Json rules = d.addChannel("1", "201", "rules", 0, "200", 6);
        channel("201")["topic"] = "Be nice";
        channel("201")["rate_limit_per_user"] = 30;
        channel("201")["permission_overwrites"] =
            jarr({jobj({{"id", "1"}, {"type", 0}, {"allow", "1024"}, {"deny", "2048"}}),
                  jobj({{"id", "70"}, {"type", 0}, {"allow", "2048"}, {"deny", "0"}}),
                  jobj({{"id", "31"}, {"type", 1}, {"allow", "8192"}, {"deny", "0"}})});
        d.addChannel("1", "202", "memes", 0, "200", 7);
        d.addChannel("1", "203", "Lounge", 2, "200", 8);
        channel("203")["user_limit"] = 5;
    }

    Json& channel(const std::string& id) {
        for (Json& c : d.guilds["1"].channels)
            if (c["id"].asStr() == id)
                return c;
        throw std::runtime_error("no channel " + id);
    }

    void on(Json cfg = Json::object()) {
        cfg["enabled"] = true;
        if (!cfg.has("channel"))
            cfg["channel"] = "101";
        E().store.setGs("1", "module.antinuke", modules::normalize("antinuke", cfg));
        online();
    }

    /// the event Discord sends when the bot connects
    void online() {
        ready();
        E().ensureGuild("1", true);
        E().dispatch("GUILD_CREATE", guildJson());
        E().tick();
    }

    Json guildJson() {
        Json ch = Json::array(), ro = Json::array(), me = Json::array();
        for (auto& c : d.guilds["1"].channels)
            ch.push(c);
        for (auto& x : d.guilds["1"].roles)
            ro.push(x);
        for (auto& kv : d.guilds["1"].members)
            me.push(kv.second);
        return jobj({{"id", "1"},
                     {"name", "Test Server"},
                     {"owner_id", "10"},
                     {"channels", ch},
                     {"roles", ro},
                     {"members", me}});
    }

    void audit(const std::string& uid, int type, const std::string& target, const Json& extra = Json()) {
        Json x = jobj({{"guild_id", "1"}, {"user_id", uid}, {"action_type", type}, {"target_id", target}});
        for (const auto& k : extra.keys())
            x[k] = extra[k];
        E().dispatch("GUILD_AUDIT_LOG_ENTRY_CREATE", x);
    }

    /// what happens in Discord when somebody deletes a channel
    void del(const std::string& uid, const std::string& id, bool auditFirst = false) {
        Json gone = channel(id);
        gone["guild_id"] = "1";
        auto& v = d.guilds["1"].channels;
        v.erase(std::remove_if(v.begin(), v.end(), [&](const Json& c) { return c["id"].asStr() == id; }),
                v.end());
        if (auditFirst)
            audit(uid, 12, id);
        E().dispatch("CHANNEL_DELETE", gone);
        for (Json& c : v)
            if (c["parent_id"].asStr() == id) {
                c["parent_id"] = Json();
                Json u = c;
                u["guild_id"] = "1";
                E().dispatch("CHANNEL_UPDATE", u);
            }
        if (!auditFirst)
            audit(uid, 12, id);
    }

    void delRole(const std::string& uid, const std::string& id) {
        auto& v = d.guilds["1"].roles;
        v.erase(std::remove_if(v.begin(), v.end(), [&](const Json& c) { return c["id"].asStr() == id; }),
                v.end());
        for (auto& kv : d.guilds["1"].members) {
            Json keep = Json::array();
            for (const Json& x : kv.second["roles"].arr())
                if (x.asStr() != id)
                    keep.push(x);
            kv.second["roles"] = keep;
        }
        E().dispatch("GUILD_ROLE_DELETE", jobj({{"guild_id", "1"}, {"role_id", id}}));
        audit(uid, 32, id);
    }

    /// null when there is none (or more than one)
    Json named(const std::string& name) {
        Json hit;
        for (const Json& c : d.guilds["1"].channels)
            if (c["name"].asStr() == name) {
                if (hit.isObj())
                    return Json();
                hit = c;
            }
        return hit;
    }

    Json roleNamed(const std::string& name) {
        for (const Json& c : d.guilds["1"].roles)
            if (c["name"].asStr() == name)
                return c;
        return Json();
    }

    Json say(const std::string& uid, const std::string& text, const std::string& cid, double ago) {
        Json m = msg(uid, text, cid, snow(ago));
        m["timestamp"] = isoUtc(nowSec() - ago);
        d.messages[cid].push_back(m);
        E().dispatch("MESSAGE_CREATE", m);
        return m;
    }

    bool hasRole(const std::string& uid, const std::string& rid) {
        const Json m = member(uid);
        for (const Json& x : m["roles"].arr())
            if (x.asStr() == rid)
                return true;
        return false;
    }

    std::vector<Json> hookedTo(const std::string& cid) {
        std::vector<Json> v;
        for (const Json& x : d.hooked)
            if (x["channel_id"].asStr() == cid)
                v.push_back(x);
        return v;
    }
};
}  // namespace

TEST(guard_puts_back_what_a_rogue_admin_deleted) {
    Attack r;
    r.on(jobj({{"channels", 2}}));
    Engine& e = r.E();
    e.store.setGs("1", "module.sticky",
                  jobj({{"enabled", true},
                        {"items", jarr({jobj({{"channel", "202"}, {"text", "Read <#201> first"}})})}}));
    // the category goes first: its channels lose their parent before they are deleted themselves
    r.del("31", "200");
    r.del("31", "201");
    CHECK(r.hasRole("31", "55"));
    r.del("31", "202", true);
    CHECK_EQ(r.member("31")["roles"].size(), (size_t)0);
    // one more that was already on its way
    r.del("31", "203");
    e.tick();

    Json cat = r.named("COMMUNITY"), rules = r.named("rules"), memes = r.named("memes"),
         lounge = r.named("Lounge");
    CHECK(cat.isObj() && rules.isObj() && memes.isObj() && lounge.isObj());
    std::string cid = cat["id"].asStr();
    CHECK(cid != "200");
    for (const Json& c : {rules, memes, lounge})
        CHECK_EQ(c["parent_id"].asStr(), cid);
    CHECK_EQ(rules["topic"].asStr(), "Be nice");
    CHECK_EQ(rules["rate_limit_per_user"].asInt(), 30LL);
    CHECK_EQ(lounge["user_limit"].asInt(), 5LL);
    CHECK_EQ(lounge["type"].asInt(), 2LL);
    // the permissions are the same, without the griefer's own entry
    CHECK_EQ(rules["permission_overwrites"].size(), (size_t)2);
    CHECK_EQ(rules["permission_overwrites"].at(0)["deny"].text(), "2048");
    CHECK_EQ(rules["position"].asInt(), 6LL);
    // settings point at the new channels, also inside a text
    Json sticky = e.modules.cfg("1", "sticky")["items"].at(0);
    CHECK_EQ(sticky["channel"].asStr(), memes["id"].asStr());
    CHECK_EQ(sticky["text"].asStr(), "Read <#" + rules["id"].asStr() + "> first");
    // the owner heard about it, and nothing is built twice
    CHECK(contains(join(r.dmsTo("10"), "\n"), "Put back: 4 channels"));
    size_t n = r.d.guilds["1"].channels.size();
    e.tick();
    e.tick();
    CHECK_EQ(r.d.guilds["1"].channels.size(), n);
    CHECK_EQ(e.guard.state("1")["missing"].asInt(), 0LL);
}

TEST(guard_brings_messages_back_with_names_and_pictures) {
    Attack r;
    r.d.users["21"]["avatar"] = "abc123";
    r.d.guilds["1"].members["21"]["user"]["avatar"] = "abc123";
    r.on(jobj({{"channels", 0}, {"messages", 5}}));
    Engine& e = r.E();
    r.say("21", "too old, only five come back", "202", 9000);
    r.say("21", "first @everyone", "202", 8000);
    r.say("22", "second", "202", 7990);
    Json bad = r.say("22", "removed by a moderator", "202", 7980);
    e.dispatch("MESSAGE_DELETE", jobj({{"guild_id", "1"}, {"channel_id", "202"}, {"id", bad["id"]}}));
    r.d.files["https://cdn.discordapp.com/attachments/1/2/cat.png?ex=1"] = "PNGDATA";
    Json pic = r.msg("21", "", "202", snow(500));
    pic["timestamp"] = isoUtc(nowSec() - 500);
    pic["attachments"] = jarr({jobj({{"url", "https://cdn.discordapp.com/attachments/1/2/cat.png?ex=1"},
                                     {"content_type", "image/png"}})});
    e.dispatch("MESSAGE_CREATE", pic);
    Json lost = r.msg("21", "look", "202", snow(400));
    lost["timestamp"] = isoUtc(nowSec() - 400);
    lost["attachments"] = jarr({jobj({{"url", "https://cdn.discordapp.com/attachments/1/3/gone.zip"}})});
    e.dispatch("MESSAGE_CREATE", lost);
    r.d.addMember("1", "33", "Discord Fan", {});
    e.dispatch("MESSAGE_CREATE", [&] {
        Json m = r.msg("33", "last", "202", snow(300));
        m["timestamp"] = isoUtc(nowSec() - 300);
        return m;
    }());

    r.del("31", "202");
    e.tick();
    std::string now = r.named("memes")["id"].asStr();
    auto got = r.hookedTo(now);
    CHECK_EQ(got.size(), (size_t)5);
    CHECK(startsWith(got[0]["content"].asStr(), "first @everyone"));
    CHECK(startsWith(got[1]["content"].asStr(), "second"));
    // the time it was written, as Discord's own small text
    CHECK(contains(got[0]["content"].asStr(), "-# <t:"));
    CHECK_EQ(got[0]["username"].asStr(), "alice");
    CHECK(contains(got[0]["avatar_url"].asStr(), "/avatars/21/abc123.png"));
    // nobody is pinged a second time
    for (const Json& m : got) {
        CHECK(m["allowed_mentions"]["parse"].isArr());
        CHECK_EQ(m["allowed_mentions"]["parse"].size(), (size_t)0);
    }
    CHECK_EQ(got[2]["attachments"].size(), (size_t)1);
    CHECK(contains(got[3]["content"].asStr(), "could not be brought back"));
    // a name Discord would refuse
    CHECK_EQ(got[4]["username"].asStr(), "Member");
    CHECK(!contains(Json(jobj({{"all", got[1]}})).dump() + got[4].dump(), "removed by a moderator"));
    // the webhook is gone, so nobody else can use it
    CHECK(r.d.webhooks.empty());

    // Discord echoes the reposts: they are not saved twice
    MessageQuery q;
    q.channelId = now;
    size_t before = e.store.messages("1", q).size();
    for (const Json& m : got) {
        Json x = m;
        x["guild_id"] = "1";
        x["author"] = jobj({{"id", m["webhook_id"]}, {"username", m["username"]}, {"bot", true}});
        e.dispatch("MESSAGE_CREATE", x);
    }
    CHECK_EQ(e.store.messages("1", q).size(), before);

    // a second attack on the rebuilt channel: nothing is lost on the second round either
    r.d.hooked.clear();
    r.d.addMember("1", "34", "second", {"55"});
    e.ensureGuild("1", true);
    // the reposted messages carry an id a few seconds in the future (see the fake)
    sleepMs(4200);
    r.del("34", now);
    e.tick();
    got = r.hookedTo(r.named("memes")["id"].asStr());
    CHECK_EQ(got.size(), (size_t)5);
    CHECK(startsWith(got[0]["content"].asStr(), "first @everyone"));
    CHECK(startsWith(got[1]["content"].asStr(), "second"));
}

TEST(guard_rebuilds_roles_and_gives_them_back) {
    Attack r;
    r.on(jobj({{"roles", 1}}));
    Engine& e = r.E();
    e.store.setGs("1", "module.verify", jobj({{"enabled", true}, {"role", "70"}}));
    r.delRole("31", "50");
    r.delRole("31", "70");
    CHECK_EQ(r.member("31")["roles"].size(), (size_t)0);
    e.tick();
    Json mod = r.roleNamed("Mod"), mem = r.roleNamed("Member");
    CHECK(mod.isObj() && mem.isObj());
    CHECK(permBits(mod["permissions"]) & P::KICK_MEMBERS);
    CHECK_EQ(mod["position"].asInt(), 5LL);
    CHECK(r.hasRole("11", mod["id"].asStr()));
    CHECK(r.hasRole("21", mem["id"].asStr()) && r.hasRole("22", mem["id"].asStr()));
    // not to the one who did it
    CHECK(!r.hasRole("31", mem["id"].asStr()));
    CHECK_EQ(e.modules.cfg("1", "verify")["role"].asStr(), mem["id"].asStr());
    // a channel deleted by the next one still knows who may write in it
    r.d.addMember("1", "35", "other", {"55"});
    e.ensureGuild("1", true);
    e.store.setGs("1", "module.antinuke",
                  modules::normalize("antinuke", jobj({{"enabled", true}, {"channels", 0}})));
    r.del("35", "201");
    e.tick();
    CHECK(contains(r.named("rules")["permission_overwrites"].dump(), mem["id"].asStr()));
}

TEST(guard_leaves_the_owner_and_trusted_people_alone) {
    Attack r;
    r.on(jobj({{"channels", 0}, {"trusted", "32"}}));
    Engine& e = r.E();
    r.del("10", "201");
    r.del("32", "202");
    e.tick();
    CHECK(!r.named("rules").isObj());
    CHECK(!r.named("memes").isObj());
    CHECK(r.hasRole("32", "55"));
    // a ticket the bot closes itself is not even listed
    r.del("900", "203");
    Json s = e.guard.state("1");
    CHECK_EQ(s["lost"].size(), (size_t)2);
    CHECK_EQ(s["missing"].asInt(), 2LL);
    // but the owner can change their mind: one channel, and its category is not needed
    CHECK(contains(errOf([&] { e.guard.rebuild("1", jarr({"999"}), "x"); }), "Nothing is missing"));
    e.invoke("guardRebuild", jobj({{"gid", "1"}, {"ids", jarr({"201"})}}));
    e.tick();
    CHECK_EQ(r.named("rules")["parent_id"].asStr(), "200");
    CHECK(!r.named("memes").isObj());
}

TEST(guard_undoes_spam_channels_and_renames) {
    Attack r;
    r.on(jobj({{"made", 3}}));
    Engine& e = r.E();
    // renamed first, then a wall of new channels
    r.channel("201")["name"] = "hacked";
    Json up = r.channel("201");
    up["guild_id"] = "1";
    e.dispatch("CHANNEL_UPDATE", up);
    r.audit("31", 11, "201");
    for (int i = 0; i < 6; i++) {
        std::string id = std::to_string(700 + i);
        Json c = r.d.addChannel("1", id, "lol", 0);
        c["guild_id"] = "1";
        e.dispatch("CHANNEL_CREATE", c);
        r.audit("31", 10, id);
    }
    CHECK_EQ(r.member("31")["roles"].size(), (size_t)0);
    e.tick();
    CHECK(r.named("rules").isObj());
    for (const Json& c : r.d.guilds["1"].channels)
        CHECK(c["name"].asStr() != "lol");
    // his own spam isn't "something that went missing"
    CHECK_EQ(e.guard.state("1")["missing"].asInt(), 0LL);
}

TEST(guard_stops_everyone_getting_admin_and_friends_helping) {
    Attack r;
    r.on();
    Engine& e = r.E();
    Json all = r.d.guilds["1"].roles[0];
    std::string old = all["permissions"].asStr();
    all["permissions"] = "8";
    r.d.guilds["1"].roles[0]["permissions"] = "8";
    e.dispatch("GUILD_ROLE_UPDATE", jobj({{"guild_id", "1"}, {"role", all}}));
    r.audit(
        "31", 31, "1",
        jobj({{"changes", jarr({jobj({{"key", "permissions"}, {"old_value", old}, {"new_value", "8"}})})}}));
    CHECK_EQ(r.member("31")["roles"].size(), (size_t)0);
    e.tick();
    CHECK_EQ(r.d.guilds["1"].roles[0]["permissions"].asStr(), old);
    // a friend hands the admin role back: taken away again
    r.d.guilds["1"].members["31"]["roles"] = jarr({"55"});
    r.audit("32", 25, "31");
    CHECK_EQ(r.member("31")["roles"].size(), (size_t)0);
    // the owner may do it
    r.d.guilds["1"].members["31"]["roles"] = jarr({"55"});
    r.audit("10", 25, "31");
    CHECK_EQ(r.member("31")["roles"].size(), (size_t)1);
    CHECK(!e.guard.isCulprit("1", "31"));
}

TEST(guard_gives_roles_back_after_a_mistake) {
    Attack r;
    r.on(jobj({{"channels", 0}}));
    Engine& e = r.E();
    r.del("31", "202");
    e.tick();
    Json s = e.guard.state("1");
    CHECK_EQ(s["people"].size(), (size_t)1);
    CHECK_EQ(s["people"].at(0)["name"].asStr(), "griefer");
    Json done = e.invoke("guardRoles", jobj({{"gid", "1"}, {"userId", "31"}}));
    CHECK(contains(done["text"].asStr(), "2 roles back"));
    CHECK(r.hasRole("31", "55") && r.hasRole("31", "70"));
    CHECK_EQ(e.guard.state("1")["people"].size(), (size_t)0);
}

TEST(guard_does_not_rebuild_while_the_griefer_can_go_on) {
    Attack r;
    // his power comes from a role above the bot
    r.d.addRole("1", "81", "Co-Owner", 30, "8");
    r.d.addMember("1", "36", "coowner", {"81", "70"});
    r.on(jobj({{"channels", 0}}));
    Engine& e = r.E();
    CHECK(contains(e.guard.state("1")["problems"].dump(), "Co-Owner"));
    r.del("36", "202");
    e.tick();
    CHECK(!r.named("memes").isObj());
    CHECK(contains(join(r.dmsTo("10"), "\n"), "COULD NOT STOP THEM"));
    CHECK(!r.hasRole("36", "70"));
    // the owner deals with him and presses the button
    e.guard.rebuild("1", Json::array(), "owner");
    e.tick();
    CHECK(r.named("memes").isObj());
}

TEST(guard_slow_deletions_count_too) {
    Attack r;
    r.on(jobj({{"channels", 1}, {"seconds", 10}}));
    for (int i = 0; i < 8; i++)
        r.d.addChannel("1", std::to_string(500 + i), "x" + std::to_string(i));
    r.online();
    Engine& e = r.E();
    // one is allowed; many in an hour are not, however slowly they come
    r.audit("31", 12, "500");
    CHECK(r.hasRole("31", "55"));
    e.modules.ageCounters(20);
    for (int i = 1; i < 5; i++) {
        r.audit("31", 12, std::to_string(500 + i));
        CHECK(r.hasRole("31", "55"));
        e.modules.ageCounters(20);
    }
    r.audit("31", 12, "505");
    CHECK_EQ(r.member("31")["roles"].size(), (size_t)0);
    // "remove inactive members" counts every one of them
    r.audit("32", 21, "", jobj({{"options", jobj({{"members_removed", "40"}})}}));
    CHECK_EQ(r.member("32")["roles"].size(), (size_t)0);
}

TEST(guard_goes_on_after_errors_and_a_restart) {
    Attack r;
    r.on(jobj({{"channels", 0}}));
    r.say("21", "still here", "202", 100);
    // Discord is down in the middle of it
    r.d.failContains = "POST /guilds/1/channels";
    r.d.failStatus = 503;
    r.del("31", "202");
    r.E().tick();
    CHECK(!r.named("memes").isObj());
    CHECK_EQ(r.E().guard.state("1")["lost"].at(0)["state"].asStr(), "queued");
    r.d.failContains.clear();
    // the program is closed and started again
    std::string home = r.E().home;
    r.e.reset();
    EngineOptions o;
    o.threads = false;
    o.premium = [] {
        return true;
    };
    r.e.reset(new Engine(&r.d, &r.cfg, home, o));
    r.e->api.sleeper = [](double) {
    };
    r.online();
    Json memes = r.named("memes");
    CHECK(memes.isObj());
    CHECK_EQ(memes["parent_id"].asStr(), "200");
    CHECK_EQ(r.hookedTo(memes["id"].asStr()).size(), (size_t)1);

    // one channel Discord refuses for good doesn't stop the rest
    r.d.addMember("1", "37", "again", {"55"});
    r.E().ensureGuild("1", true);
    r.d.guilds["1"].botMayManageChannels = false;
    r.del("37", "201");
    r.E().tick();
    Json row = r.E().guard.state("1")["lost"].at(0);
    CHECK_EQ(row["state"].asStr(), "failed");
    CHECK(!row["error"].asStr().empty());
    r.d.guilds["1"].botMayManageChannels = true;
    r.E().guard.rebuild("1", Json(), "owner");
    r.E().tick();
    CHECK(r.named("rules").isObj());
}

TEST(guard_notices_deletions_while_the_bot_was_offline) {
    Attack r;
    r.on();
    auto& v = r.d.guilds["1"].channels;
    v.erase(
        std::remove_if(v.begin(), v.end(),
                       [](const Json& c) { return c["id"].asStr() == "200" || c["id"].asStr() == "201"; }),
        v.end());
    r.d.audit.push_back(jobj({{"action_type", 12}, {"target_id", "201"}, {"user_id", "31"}}));
    r.online();
    Json s = r.E().guard.state("1");
    CHECK_EQ(s["missing"].asInt(), 2LL);
    CHECK(contains(s["lost"].dump(), "griefer"));
    CHECK(contains(r.sentTo("101").back().dump(), "while the bot was offline"));
    r.E().guard.rebuild("1", Json::array(), "owner");
    r.E().tick();
    CHECK_EQ(r.named("rules")["parent_id"].asStr(), r.named("COMMUNITY")["id"].asStr());
    // the channels that stayed are in the category again
    CHECK_EQ(r.named("memes")["parent_id"].asStr(), r.named("COMMUNITY")["id"].asStr());
}

TEST(guard_copy_waits_until_it_is_quiet) {
    Attack r;
    r.on();
    Engine& e = r.E();
    CHECK_EQ(e.guard.state("1")["channels"].asInt(), 8LL);
    r.del("31", "202");
    e.tick();
    CHECK_EQ(e.guard.state("1")["channels"].asInt(), 8LL);
    e.guard.quietSeconds = 0;
    e.tick();
    CHECK_EQ(e.guard.state("1")["channels"].asInt(), 7LL);
    // switched off: nothing is kept
    e.store.setGs("1", "module.antinuke", jobj({{"enabled", false}}));
    r.del("31", "201");
    CHECK_EQ(e.guard.state("1")["lost"].size(), (size_t)1);
    CHECK(contains(errOf([&] { e.guard.saveNow("1"); }), "Switch Anti-Nuke on"));
}

TEST(guard_saves_older_messages_when_switched_on) {
    Attack r;
    r.post("21", "written before Vanguard", "202");
    r.post("22", "me too", "202");
    r.on(jobj({{"channels", 0}}));
    MessageQuery q;
    q.channelId = "202";
    CHECK_EQ(r.E().store.messages("1", q).size(), (size_t)2);
    sleepMs(5);
    r.del("31", "202");
    r.E().tick();
    CHECK_EQ(r.hookedTo(r.named("memes")["id"].asStr()).size(), (size_t)2);
}

TEST(guard_works_on_its_own_thread) {
    Rig t(true);
    t.ready();
    Engine& e = t.E();
    e.store.setGs("1", "module.antinuke",
                  modules::normalize("antinuke", jobj({{"enabled", true}, {"channels", 0}})));
    t.d.addMember("1", "40", "bad", {"70"});
    e.ensureGuild("1", true);
    e.guard.tick();
    Json gone = e.cache.channel("1", "102");
    gone["guild_id"] = "1";
    {
        std::lock_guard<std::recursive_mutex> l(t.d.mu);
        auto& v = t.d.guilds["1"].channels;
        v.erase(v.begin() + 2);
    }
    e.dispatch("CHANNEL_DELETE", gone);
    e.dispatch("GUILD_AUDIT_LOG_ENTRY_CREATE",
               jobj({{"guild_id", "1"}, {"user_id", "40"}, {"action_type", 12}, {"target_id", "102"}}));
    CHECK(waitFor([&] {
        Json s = e.guard.state("1");
        return s["lost"].size() == 1 && s["lost"].at(0)["state"].asStr() == "back" && !s["running"].asBool();
    }));
    // closing the program in the middle must not hang
    e.shutdown();
}
