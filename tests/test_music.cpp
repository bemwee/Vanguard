// Music from end to end: the bot joins a pretend voice server, and somebody there listens.
#include <cmath>
#include <fstream>
#include "botrig.h"
#include "fake_voice.h"
#include "tone_mp3.h"
#include "../src/core/player.h"

using namespace vg;
using rig::errOf;
using rig::Rig;
using rig::waitFor;

namespace {
int g_seq = 100;

std::string ev(const std::string& t, const Json& d) {
    return jobj({{"op", 0}, {"t", t}, {"s", ++g_seq}, {"d", d}}).dump();
}

/// a bot that is online, a voice server, and a folder with songs. "tone 440.mp3" is a tone of 440 Hz.
struct Band {
    fake::Voice voice{"102", "900"};
    double seconds = 60;
    Rig r;

    Band()
        : r(true, true, [this](const std::string& path, std::string& err) -> std::unique_ptr<AudioSource> {
              std::string n = baseName(path);
              if (contains(n, "broken")) {
                  err = "Windows can't play this file.";
                  return nullptr;
              }
              return fake::tone(std::atof(n.substr(n.find(' ') + 1).c_str()),
                                contains(n, "short") ? 0.4 : seconds);
          }) {
        r.d.voice = &voice;
        for (const char* n : {"tone 440.mp3", "tone 1000.mp3", "short 700.mp3", "broken.mp3", "readme.txt"})
            atomicWrite(pathJoin(folder(), n), "x");
    }

    ~Band() { r.e->stop(); }

    std::string folder() {
        makeDirs(r.td.file("music"));
        return r.td.file("music");
    }

    void online(const std::string& listener = "102") {
        r.d.deliver("{\"op\":10,\"d\":{\"heartbeat_interval\":45000}}");
        r.E().start();
        r.d.deliver(ev("READY", jobj({{"session_id", "s"},
                                      {"resume_gateway_url", "wss://resume.test"},
                                      {"user", jobj({{"id", "900"}, {"username", "RestoreBot"}})},
                                      {"application", jobj({{"id", "111222333444555666"}})}})));
        Json g =
            jobj({{"id", "1"}, {"name", "Test Server"}, {"owner_id", "10"}, {"voice_states", Json::array()}});
        g["channels"] = Json::array();
        for (auto& c : r.d.guilds["1"].channels)
            g["channels"].push(c);
        g["roles"] = Json::array();
        for (auto& c : r.d.guilds["1"].roles)
            g["roles"].push(c);
        g["members"] = Json::array();
        for (auto& kv : r.d.guilds["1"].members)
            g["members"].push(kv.second);
        if (!listener.empty())
            g["voice_states"].push(jobj({{"user_id", "21"}, {"channel_id", listener}}));
        r.d.deliver(ev("GUILD_CREATE", g));
        CHECK(waitFor([&] { return r.E().gatewayState() == "online" && r.E().cache.hasGuild("1"); }));
        r.E().music.setFolder(folder());
    }

    void play(const std::string& what) { r.E().music.play("1", "102", {r.E().music.find(what)}); }

    Json state() { return r.E().music.state("1"); }

    std::string now() { return state()["now"]["title"].asStr(); }

    size_t heardMs() {
        std::lock_guard<std::recursive_mutex> l(voice.mu);
        return voice.heard.size() / 96;
    }

    /// the newest sound the listener got
    std::vector<int16_t> latest(size_t ms) {
        std::lock_guard<std::recursive_mutex> l(voice.mu);
        size_t n = std::min(voice.heard.size(), ms * 96);
        return std::vector<int16_t>(voice.heard.end() - (long)n, voice.heard.end());
    }

    bool hears(size_t ms) {
        size_t had = heardMs();
        return waitFor([&] { return heardMs() >= had + ms; }, 8000);
    }

    std::string problem() {
        std::lock_guard<std::recursive_mutex> l(voice.mu);
        return voice.error;
    }
};
}  // namespace

TEST(music_is_heard_in_the_voice_channel) {
    Band b;
    b.online();
    CHECK_EQ(b.r.E().music.play("1", "102", {b.r.E().music.find("tone 440")}),
             std::string("Playing \xE2\x80\x9Ctone 440\xE2\x80\x9D."));
    CHECK(b.hears(1200));
    CHECK(fake::purity(b.latest(600), 440) > 0.98);
    CHECK_EQ(b.problem(), std::string());
    CHECK_EQ(b.voice.identified, 1);
    CHECK_EQ(b.voice.unreadable, 0);
    CHECK_EQ(b.voice.speaking, 1);
    CHECK_EQ(b.voice.identify["session_id"].asStr(), std::string("vs-900"));
    CHECK_EQ(b.voice.identify["max_dave_protocol_version"].asInt(), 1LL);
    CHECK_EQ(b.voice.protocol["data"]["address"].asStr(), std::string("203.0.113.7"));
    CHECK_EQ(b.voice.protocol["data"]["port"].asInt(), 51234LL);
    Json s = b.state();
    CHECK(s["connected"].asBool());
    CHECK_EQ(s["channel_name"].asStr(), std::string("Voice"));
    CHECK(s["now"]["at"].asNum() > 1.0);
    // 20 ms at a time, not faster and not slower
    double t0 = nowSec();
    size_t had = b.heardMs();
    sleepMs(1500);
    double ratio = (double)(b.heardMs() - had) / ((nowSec() - t0) * 1000);
    CHECK(ratio > 0.9 && ratio < 1.1);
    b.r.E().music.control("1", "leave", Json());
    CHECK(waitFor([&] { return b.r.d.voiceLeaves == 1; }));
    CHECK(waitFor([&] { return b.voice.silences == 5; }));
}

TEST(music_works_with_the_other_ciphers_and_group_makers) {
    for (int i = 0; i < 3; i++) {
        Band b;
        b.voice.daveVersion = i == 2 ? 0 : 1;
        b.voice.botMakesGroup = i == 0;
        if (i)
            b.voice.mode = "aead_xchacha20_poly1305_rtpsize";
        b.online();
        b.play("tone 1000");
        CHECK(b.hears(500));
        CHECK(fake::purity(b.latest(300), 1000) > 0.98);
        CHECK_EQ(b.problem(), std::string());
        CHECK_EQ(b.voice.unreadable, 0);
    }
}

TEST(music_goes_on_when_people_come_and_lines_drop) {
    Band b;
    b.online();
    b.play("tone 440");
    CHECK(b.hears(300));
    b.voice.someoneJoins();
    CHECK(waitFor([&] { return b.voice.transitions == 2; }));
    CHECK(b.hears(400));
    CHECK_EQ(b.voice.unreadable, 0);
    CHECK_EQ(b.voice.identified, 1);

    // the server and the bot no longer agree about the group
    b.voice.sendRubbish();
    CHECK(waitFor([&] { return b.voice.invalid == 1; }));
    CHECK(b.hears(400));
    CHECK(fake::purity(b.latest(200), 440) > 0.98);

    // a short dropout: same session
    b.voice.hangUp(1006);
    CHECK(waitFor([&] { return b.voice.resumed == 1; }, 8000));
    CHECK(b.hears(300));
    CHECK_EQ(b.voice.identified, 1);

    // the session is over: a new one
    b.voice.hangUp(4006);
    CHECK(waitFor([&] { return b.voice.identified == 2; }, 12000));
    CHECK(b.hears(300));
    CHECK_EQ(b.problem(), std::string());
    CHECK_EQ(b.now(), std::string("tone 440"));
}

TEST(music_queue_and_buttons) {
    Band b;
    b.online();
    Music& m = b.r.E().music;
    b.play("short 700");
    b.play("broken");
    b.play("tone 440");
    b.play("tone 1000");
    CHECK_EQ(b.state()["waiting"].asInt() + (b.now().empty() ? 0 : 1), 4LL);
    // the broken file is left out, and people are told
    CHECK(waitFor([&] { return b.now() == "tone 440"; }, 8000));
    CHECK(contains(b.state()["note"].asStr(), "broken"));
    CHECK(b.hears(200));

    m.control("1", "pause", Json());
    CHECK(waitFor([&] { return b.voice.speaking == 0; }));
    size_t had = b.heardMs();
    sleepMs(200);
    CHECK(b.heardMs() <= had + 20);
    m.control("1", "resume", Json());
    CHECK(b.hears(200));

    m.control("1", "loop", "queue");
    m.control("1", "skip", Json());
    CHECK(waitFor([&] { return b.now() == "tone 1000"; }));
    CHECK_EQ(b.state()["queue"].at(0)["title"].asStr(), std::string("tone 440"));
    m.control("1", "volume", 20);
    CHECK(b.hears(400));
    int peak = 0;
    for (int16_t v : b.latest(100))
        peak = std::max(peak, std::abs((int)v));
    CHECK(peak > 500 && peak < 1500);
    CHECK(!errOf([&] { m.control("1", "remove", 9); }).empty());
    m.control("1", "remove", 0);
    CHECK_EQ(b.state()["waiting"].asInt(), 0LL);
    m.control("1", "stop", Json());
    CHECK(waitFor([&] { return b.now().empty(); }));
    // still in the channel, volume and loop are remembered
    CHECK_EQ(b.r.d.voiceLeaves, 0);
    CHECK_EQ(b.state()["volume"].asInt(), 20LL);
    CHECK(!errOf([&] { m.control("1", "skip", Json()); }).empty());
}

TEST(music_when_the_bot_is_moved_thrown_out_or_alone) {
    Band b;
    b.r.d.addChannel("1", "104", "Other", 2);
    b.online();
    b.play("tone 440");
    CHECK(b.hears(200));
    // alone: it waits, and goes on where it was
    b.r.d.voiceState("21", "");
    CHECK(waitFor([&] { return b.state()["alone"].asBool(); }));
    size_t had = b.heardMs();
    sleepMs(300);
    CHECK(b.heardMs() <= had + 60);
    b.r.d.voiceState("21", "102");
    CHECK(b.hears(200));
    // somebody presses Disconnect: it doesn't fight back
    b.r.d.voiceState("900", "");
    CHECK(waitFor([&] { return b.state()["channel"].asStr().empty(); }));
    sleepMs(300);
    CHECK_EQ(b.r.d.voiceJoins, 1);
    CHECK(contains(b.state()["note"].asStr(), "disconnected"));
    CHECK_EQ(b.state()["waiting"].asInt(), 1LL);
    // Play brings it back
    b.r.E().music.control("1", "resume", Json());
    CHECK(b.hears(200));
    CHECK_EQ(b.r.d.voiceJoins, 2);
}

TEST(music_refuses_channels_it_cant_use) {
    Band b;
    b.r.d.addChannel("1", "105", "Stage", 13);
    b.r.d.guilds["1"].roles[2]["permissions"] = "0";
    Json closed = b.r.d.addChannel("1", "106", "Closed", 2);
    b.r.d.guilds["1"].channels.back()["permission_overwrites"] =
        jarr({jobj({{"id", "1"}, {"type", 0}, {"allow", "0"}, {"deny", std::to_string(P::SPEAK)}})});
    b.online();
    Music& m = b.r.E().music;
    Track t = m.find("tone 440");
    CHECK(!errOf([&] { m.play("1", "100", {t}); }).empty());
    CHECK(!errOf([&] { m.play("1", "105", {t}); }).empty());
    CHECK(!errOf([&] { m.play("1", "106", {t}); }).empty());
    CHECK(!errOf([&] { m.play("1", "", {t}); }).empty());
    CHECK(!errOf([&] { m.find("no such song"); }).empty());
    CHECK(!errOf([&] { m.find(""); }).empty());
    CHECK_EQ(b.r.d.voiceJoins, 0);
}

TEST(music_library_and_stations) {
    Band b;
    Music& m = b.r.E().music;
    CHECK_EQ(m.library("")["count"].asInt(), 0LL);
    m.setFolder(b.folder());
    // four music files, no text file
    CHECK_EQ(m.library("")["count"].asInt(), 4LL);
    CHECK_EQ(m.library("440")["rows"].at(0)["title"].asStr(), std::string("tone 440"));
    atomicWrite(pathJoin(b.folder(), "07 - Seven_Seas.mp3"), "x");
    atomicWrite(pathJoin(b.folder(), "99 Balloons.mp3"), "x");
    CHECK_EQ(m.library("")["count"].asInt(), 4LL);
    m.rescan();
    CHECK_EQ(m.library("seas")["rows"].at(0)["title"].asStr(), std::string("Seven Seas"));
    CHECK_EQ(m.library("balloons")["rows"].at(0)["title"].asStr(), std::string("99 Balloons"));

    m.addStation("Jazz", "https://radio.test/jazz.mp3");
    CHECK(!errOf([&] { m.addStation("Jazz 2", "https://radio.test/jazz.mp3"); }).empty());
    CHECK(!errOf([&] { m.addStation("", "https://radio.test/x"); }).empty());
    CHECK(!errOf([&] { m.addStation("File", "file:///C:/x.mp3"); }).empty());
    CHECK(!errOf([&] { m.addStation("Tube", "https://www.youtube.com/watch?v=1"); }).empty());
    Json row = m.library("jazz")["rows"].at(0);
    CHECK(row["radio"].asBool());
    CHECK(m.find(row["id"].asStr()).radio);
    Json s = m.suggestions("se");
    CHECK_EQ(s.at(0)["name"].asStr(), std::string("Seven Seas"));
    CHECK_EQ(m.find(s.at(0)["value"].asStr()).title, std::string("Seven Seas"));
    m.removeStation(row["id"].asStr());
    CHECK_EQ(m.library("jazz")["count"].asInt(), 0LL);
}

TEST(music_resampler_keeps_pitch_and_length) {
    for (int rate : {8000, 22050, 44100, 48000, 96000}) {
        for (int ch : {1, 2}) {
            Resampler rs(rate, ch);
            std::vector<int16_t> in, out(48000 * 4);
            for (int i = 0; i < rate; i++)
                for (int c = 0; c < ch; c++)
                    in.push_back((int16_t)(10000 * std::sin(2 * 3.14159265358979 * 440 * i / rate)));
            // in odd bites, like a decoder hands them out
            for (size_t at = 0; at < in.size() / ch; at += 577)
                rs.push(&in[at * ch], std::min<size_t>(577, in.size() / ch - at));
            rs.finish();
            size_t n = rs.pull(out.data(), 48000 * 2);
            CHECK(std::abs((long long)n - 48000) < 64);
            out.resize(n * 2);
            CHECK(fake::purity(out, 440) > 0.999);
        }
    }
}

namespace {
/// a station that sends the same bytes over and over, with a song title in between
struct Station : HttpStream {
    std::string data;
    size_t at = 0, limit, sent = 0, every, untilMeta;
    std::string meta;
    std::atomic<bool> off{false};

    Station(const std::string& type, const std::string& body, size_t max, size_t icy)
        : data(body), limit(max), every(icy), untilMeta(icy) {
        head.status = 200;
        head.headers = {{"content-type", type}};
        if (icy)
            head.headers.push_back({"icy-metaint", std::to_string(icy)});
    }

    size_t read(char* out, size_t max) override {
        size_t n = 0;
        while (n < max && sent < limit && !off) {
            if (every && !untilMeta && meta.empty()) {
                std::string t = "StreamTitle='Artist - It's a Song';StreamUrl='';";
                t.resize(64, '\0');
                meta = (char)4 + t;
                untilMeta = every;
            }
            if (!meta.empty()) {
                out[n++] = meta[0];
                meta.erase(0, 1);
                continue;
            }
            out[n++] = data[at];
            at = (at + 1) % data.size();
            sent++;
            if (every)
                untilMeta--;
        }
        return n;
    }

    void cancel() override { off = true; }
};

std::unique_ptr<HttpStream> station(const std::string& type, const std::string& body, size_t max,
                                    size_t icy = 0) {
    return std::unique_ptr<HttpStream>(new Station(type, body, max, icy));
}
}  // namespace

TEST(music_radio_decodes_and_reads_the_title) {
    std::string mp3;
    CHECK(base64Decode(kToneMp3, mp3));
    fake::Discord d;
    d.radio = [&](const std::string& url, std::string& err) -> std::unique_ptr<HttpStream> {
        if (contains(url, "list.pls"))
            return station("audio/x-scpls", "[playlist]\nFile1=https://radio.test/live\n", 43);
        if (contains(url, "page"))
            return station("text/html", "<html>", 6);
        if (contains(url, "aac"))
            return station("audio/aacp", "x", 10);
        if (contains(url, "junk"))
            return station("audio/mpeg", "this is not music. ", 100 << 20);
        if (contains(url, "live"))
            return station("audio/mpeg", mp3, mp3.size() * 3, 1000);
        err = "The station can't be reached.";
        return nullptr;
    };
    std::string err;
    std::unique_ptr<AudioSource> s = openRadio(d, "https://radio.test/list.pls", err);
    CHECK(s != nullptr);
    if (!s)
        return;
    std::vector<int16_t> all, buf(4800 * 2);
    while (size_t n = s->read(buf.data(), 4800))
        all.insert(all.end(), buf.begin(), buf.begin() + (long)(n * 2));
    CHECK_EQ(s->title(), std::string("Artist - It's a Song"));
    CHECK(all.size() / 2 > 48000 * 2);
    CHECK(fake::purity(std::vector<int16_t>(all.begin() + 9600, all.begin() + 9600 + 48000), 440) > 0.98);

    for (const char* bad : {"page", "aac", "gone"}) {
        err.clear();
        CHECK(!openRadio(d, std::string("https://radio.test/") + bad, err));
        CHECK(!err.empty());
    }
    // it says it is music, but it isn't: give up at some point
    s = openRadio(d, "https://radio.test/junk", err);
    CHECK(s && s->read(buf.data(), 4800) == 0);
}

TEST(music_radio_in_the_voice_channel) {
    std::string mp3;
    base64Decode(kToneMp3, mp3);
    Band b;
    int calls = 0;
    b.r.d.radio = [&](const std::string&, std::string&) {
        // the first time the station hangs up after a while
        return station("audio/mpeg", mp3, calls++ ? mp3.size() * 60 : mp3.size() * 3, 1000);
    };
    b.online();
    b.r.E().music.addStation("Test FM", "https://radio.test/live");
    b.play("test fm");
    CHECK(b.hears(500));
    CHECK_EQ(b.state()["now"]["song"].asStr(), std::string("Artist - It's a Song"));
    CHECK(waitFor([&] { return calls >= 2; }, 8000));
    CHECK(b.hears(500));
    CHECK_EQ(b.now(), std::string("Test FM"));
    CHECK_EQ(b.problem(), std::string());
}
