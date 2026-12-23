// Music, Levels, Giveaways & Polls: the whole way, from a click to what Discord gets
#include "../t.h"
#include "uirig.h"
using namespace uirig;

static void choose(Ui& u, const std::string& id, const std::string& label) {
    u.click(id);
    u.idle();
    u.click(id + ":" + label);
    u.idle();
}

template <class F>
static bool until(Ui& u, F f, int ms = 8000) {
    for (long long end = nowMs() + ms; nowMs() < end;) {
        if (f())
            return true;
        u.settle();
        sleepMs(10);
    }
    return f();
}

static size_t heard(fake::Voice& v) {
    std::lock_guard<std::recursive_mutex> l(v.mu);
    return v.heard.size();
}

TEST(ui_music_from_the_folder_to_the_ear) {
    fake::Voice voice("102", "900");
    Ui u(false);
    u.modServer();
    u.band(voice);
    Music& m = u.r.c->engine().music;
    m.setFolder("");
    u.go(Page::Music);
    u.idle();
    CHECK(u.seen("No music folder yet"));
    CHECK(u.seen("Nothing is playing"));
    // cancelled the first time
    u.click("mu.folder");
    CHECK(u.seen("No music folder yet"));
    u.picks["Choose your music folder"] = u.r.td.file("Music");
    u.click("mu.folder");
    u.idle();
    CHECK(u.seen("Late Train"));
    u.type("mu.search", "blue");
    u.idle();
    CHECK(!u.seen("Late Train"));
    u.click("mu.rows#0");
    // no voice channel yet
    u.click("mu.play");
    u.idle();
    CHECK(u.seen("Pick a voice channel first"));
    choose(u, "mu.channel", "Voice");
    u.click("mu.play");
    CHECK(until(u, [&] { return heard(voice) > 48000; }));
    CHECK(until(u, [&] { return m.state("1")["now"]["title"].asStr() == "Blue Hour"; }));
    u.type("mu.search", "open");
    u.idle();
    u.click("mu.rows#0");
    u.click("mu.play");
    u.click("mu.next");
    u.idle();
    CHECK_EQ(m.state("1")["waiting"].asInt(), 2LL);
    u.secs(1.2);
    u.idle();
    u.click("mu.q1.del");
    CHECK(until(u, [&] { return m.state("1")["waiting"].asInt() == 1; }));
    u.click("mu.toggle");
    CHECK(until(u, [&] { return m.state("1")["paused"].asBool(); }));
    u.secs(1.2);
    u.idle();
    u.click("mu.toggle");
    CHECK(until(u, [&] { return !m.state("1")["paused"].asBool(); }));
    u.type("mu.volume", "35");
    u.blur();
    u.click("mu.volume.set");
    CHECK(until(u, [&] { return m.state("1")["volume"].asInt() == 35; }));
    u.click("mu.loop#2");
    CHECK(until(u, [&] { return m.state("1")["loop"].asStr() == "queue"; }));
    u.click("mu.skip");
    CHECK(until(u, [&] { return m.state("1")["now"]["title"].asStr() == "Open Sky"; }));
    u.click("mu.stop");
    CHECK(until(u, [&] { return !m.state("1")["now"].isObj(); }));
    u.secs(1.2);
    u.idle();
    u.click("mu.leave");
    CHECK(until(u, [&] { return u.r.d.voiceLeaves > 0; }));

    u.type("mu.station.name", "Jazz");
    u.type("mu.station.url", "https://youtu.be/123");
    u.click("mu.station.add");
    u.idle();
    CHECK_EQ(m.library("jazz")["count"].asInt(), 0LL);
    u.type("mu.station.url", "https://radio.test/jazz");
    u.click("mu.station.add");
    u.idle();
    CHECK_EQ(m.library("jazz")["count"].asInt(), 1LL);
    u.type("mu.search", "jazz");
    u.idle();
    u.click("mu.rows#0");
    u.click("mu.station.del");
    u.idle();
    CHECK_EQ(m.library("jazz")["count"].asInt(), 0LL);
    CHECK(u.dups.empty());
}

TEST(ui_levels_and_giveaways) {
    Ui u(false);
    u.modServer();
    Engine& e = u.r.c->engine();
    e.modules.save("1", "levels", jobj({{"enabled", true}}));
    u.say("21", "hello");
    u.go(Page::Levels);
    u.idle();
    CHECK(u.seen("alice"));
    CHECK(u.seen("Level 0"));
    u.click("lv.reset");
    CHECK(u.dialogOpen());
    u.dialogCancel();
    CHECK_EQ(e.community.leaderboard("1", 9).size(), (size_t)1);
    u.click("lv.reset");
    u.dialogOk();
    u.idle();
    CHECK_EQ(e.community.leaderboard("1", 9).size(), (size_t)0);

    u.go(Page::Giveaways);
    u.idle();
    u.type("gw.prize", "Nitro");
    u.click("gw.start");
    u.idle();
    CHECK(u.seen("Pick a channel first"));
    choose(u, "gw.channel", "#general");
    choose(u, "gw.role", "Member");
    u.type("gw.time", "2h");
    u.click("gw.start");
    u.idle();
    Json g = e.community.giveaways("1").at(0);
    CHECK_EQ(g["prize"].asStr(), std::string("Nitro"));
    CHECK_EQ(g["role"].asStr(), std::string("70"));
    CHECK(g["ends"].asInt() > (long long)nowSec() + 7000);
    u.click("gw.g0.go");
    u.idle();
    CHECK(e.community.giveaways("1").at(0)["done"].asBool());
    CHECK(u.seen("Draw another winner"));

    u.type("gw.question", "Pizza?");
    u.type("gw.answers", "Yes\nNo");
    choose(u, "gw.pollchannel", "#general");
    u.click("gw.many");
    u.click("gw.ask");
    u.idle();
    std::lock_guard<std::recursive_mutex> l(u.r.d.mu);
    Json p = u.r.d.sent.back()["poll"];
    CHECK_EQ(p["answers"].size(), (size_t)2);
    CHECK(p["allow_multiselect"].asBool());
    CHECK(u.dups.empty());
}
