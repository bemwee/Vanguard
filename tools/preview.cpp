// preview.cpp - headless software renderer for the Vanguard UI (dev tool, not shipped).
// Runs the real UI code with a simulated clock/mouse, rasterises ImDrawData on the CPU and writes PPM frames.
// usage: preview <outdir> [--mod|--owner] [--small] [--look theme:shape] [--name <account>] [--ask]
//                [--open <dropdown id>] [page ...]
#include "imgui.h"
#include "../tests/ui/uirig.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <sys/stat.h>

using namespace vg;
using namespace uirig;

struct Raster {
    // RGB float
    int W, H;
    std::vector<float> px;
    unsigned char* tex = nullptr;
    int tw = 0, th = 0;

    Raster(int w, int h) : W(w), H(h), px((size_t)w * h * 3, 0.f) {}

    void sample(float u, float v, float out[4]) const {
        float x = u * tw - 0.5f, y = v * th - 0.5f;
        int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
        float fx = x - x0, fy = y - y0;
        auto at = [&](int xx, int yy, int c) {
            xx = std::min(std::max(xx, 0), tw - 1);
            yy = std::min(std::max(yy, 0), th - 1);
            return tex[((size_t)yy * tw + xx) * 4 + c] / 255.f;
        };
        for (int c = 0; c < 4; c++) {
            float a = Lerp(at(x0, y0, c), at(x0 + 1, y0, c), fx),
                  b = Lerp(at(x0, y0 + 1, c), at(x0 + 1, y0 + 1, c), fx);
            out[c] = Lerp(a, b, fy);
        }
    }

    static bool topleft(float dx, float dy) { return (dy == 0.f && dx > 0.f) || dy < 0.f; }

    void tri(const ImDrawVert& A, const ImDrawVert& B, const ImDrawVert& C, const ImVec4& clip) {
        const ImDrawVert *a = &A, *b = &B, *c = &C;
        auto edge = [](const ImVec2& p0, const ImVec2& p1, float x, float y) {
            return (p1.x - p0.x) * (y - p0.y) - (p1.y - p0.y) * (x - p0.x);
        };
        float area = edge(a->pos, b->pos, c->pos.x, c->pos.y);
        if (area == 0.f)
            return;
        if (area < 0.f) {
            std::swap(b, c);
            area = -area;
        }
        float minx = std::min({a->pos.x, b->pos.x, c->pos.x}),
              maxx = std::max({a->pos.x, b->pos.x, c->pos.x});
        float miny = std::min({a->pos.y, b->pos.y, c->pos.y}),
              maxy = std::max({a->pos.y, b->pos.y, c->pos.y});
        int x0 = std::max((int)std::floor(minx), (int)std::ceil(clip.x)),
            x1 = std::min((int)std::ceil(maxx), std::min(W, (int)std::floor(clip.z)));
        int y0 = std::max((int)std::floor(miny), (int)std::ceil(clip.y)),
            y1 = std::min((int)std::ceil(maxy), std::min(H, (int)std::floor(clip.w)));
        x0 = std::max(x0, 0);
        y0 = std::max(y0, 0);
        bool tl0 = topleft(c->pos.x - b->pos.x, c->pos.y - b->pos.y),
             tl1 = topleft(a->pos.x - c->pos.x, a->pos.y - c->pos.y),
             tl2 = topleft(b->pos.x - a->pos.x, b->pos.y - a->pos.y);
        float inv = 1.f / area;
        auto unpack = [](ImU32 c, float o[4]) {
            o[0] = (c & 255) / 255.f;
            o[1] = ((c >> 8) & 255) / 255.f;
            o[2] = ((c >> 16) & 255) / 255.f;
            o[3] = ((c >> 24) & 255) / 255.f;
        };
        float ca[4], cb[4], cc[4];
        unpack(a->col, ca);
        unpack(b->col, cb);
        unpack(c->col, cc);
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) {
                float fx = x + 0.5f, fy = y + 0.5f;
                float w0 = edge(b->pos, c->pos, fx, fy), w1 = edge(c->pos, a->pos, fx, fy),
                      w2 = edge(a->pos, b->pos, fx, fy);
                if (!(w0 > 0.f || (w0 == 0.f && tl0)))
                    continue;
                if (!(w1 > 0.f || (w1 == 0.f && tl1)))
                    continue;
                if (!(w2 > 0.f || (w2 == 0.f && tl2)))
                    continue;
                float l0 = w0 * inv, l1 = w1 * inv, l2 = w2 * inv;
                float col[4];
                for (int k = 0; k < 4; k++)
                    col[k] = ca[k] * l0 + cb[k] * l1 + cc[k] * l2;
                float t[4];
                sample(a->uv.x * l0 + b->uv.x * l1 + c->uv.x * l2, a->uv.y * l0 + b->uv.y * l1 + c->uv.y * l2,
                       t);
                float al = col[3] * t[3];
                if (al <= 0.f)
                    continue;
                float* d = &px[((size_t)y * W + x) * 3];
                for (int k = 0; k < 3; k++)
                    d[k] = col[k] * t[k] * al + d[k] * (1.f - al);
            }
    }

    void draw(ImDrawData* dd) {
        for (int n = 0; n < dd->CmdListsCount; n++) {
            const ImDrawList* cl = dd->CmdLists[n];
            for (const ImDrawCmd& cmd : cl->CmdBuffer) {
                if (cmd.UserCallback)
                    continue;
                ImVec4 clip = cmd.ClipRect;
                for (unsigned i = 0; i + 2 < cmd.ElemCount; i += 3) {
                    const ImDrawIdx* ix = cl->IdxBuffer.Data + cmd.IdxOffset + i;
                    const ImDrawVert* vb = cl->VtxBuffer.Data + cmd.VtxOffset;
                    tri(vb[ix[0]], vb[ix[1]], vb[ix[2]], clip);
                }
            }
        }
    }

    void clear(float r, float g, float b) {
        for (size_t i = 0; i < px.size(); i += 3) {
            px[i] = r;
            px[i + 1] = g;
            px[i + 2] = b;
        }
    }

    void save(const std::string& path) const {
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f)
            return;
        std::fprintf(f, "P6\n%d %d\n255\n", W, H);
        std::vector<unsigned char> o(px.size());
        for (size_t i = 0; i < px.size(); i++)
            o[i] = (unsigned char)(std::min(1.f, std::max(0.f, px[i])) * 255.f + 0.5f);
        std::fwrite(o.data(), 1, o.size(), f);
        std::fclose(f);
    }
};

// The real window on fake data, rendered to PPM files (dev tool, never shipped)
static std::string dirOut;

static void shot(Ui& u, Raster& R, const std::string& name) {
    u.settle();
    u.secs(0.5);
    ImGuiIO& io = ImGui::GetIO();
    io.DeltaTime = 1.f / 60.f;
    io.AddMousePosEvent(u.mouse.x, u.mouse.y);
    io.AddMouseButtonEvent(0, u.down);
    ImGui::NewFrame();
    u.app->Frame(ImVec2(u.W, u.H));
    ImGui::Render();
    R.clear(0.02f, 0.01f, 0.015f);
    R.draw(ImGui::GetDrawData());
    R.save(dirOut + "/" + name + ".ppm");
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr,
                     "usage: preview <outdir> [--mod|--owner] [--small] [--open <dropdown id>] [page ...]\n");
        return 1;
    }
    dirOut = argv[1];
    mkdir(argv[1], 0755);
    std::string mode, open, look, name;
    bool ask = false;
    bool small = false;
    std::vector<std::string> only;
    for (int i = 2; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--mod" || a == "--owner")
            mode = a;
        else if (a == "--small")
            small = true;
        else if (a == "--open" && i + 1 < argc)
            open = argv[++i];
        else if (a == "--look" && i + 1 < argc)
            look = argv[++i];
        else if (a == "--name" && i + 1 < argc)
            name = argv[++i];
        else if (a == "--ask")
            ask = true;
        else
            only.push_back(a);
    }
    // must outlive the window
    fake::Voice voice("102", "900");
    bool modMode = mode == "--mod", ownerMode = mode == "--owner";
    Ui u(!(modMode || ownerMode));
    if (!look.empty()) {
        u.r.cfg.set("ui.theme", look.substr(0, look.find(':')));
        u.r.cfg.set("ui.shape", look.substr(look.find(':') + 1));
    }
    if (!name.empty())
        writeFile(pathJoin(u.r.home(), "account.json"),
                  jobj({{"discord", jobj({{"id", "5"}, {"name", name}, {"handle", "bem"}})}}).dump());
    if (ask || !name.empty()) {
        u.app.reset();
        u.r.opt.askSignIn = ask;
        u.r.opt.signIn = SignInIds{"1", "1", "1", 0};
        u.r.boot();
        u.app.reset(new App(*u.r.c));
        u.app->Init();
    }
    if (small) {
        u.W = 900.f;
        u.H = 600.f;
    }
    Raster R((int)u.W, (int)u.H);
    ImGuiIO& io = ImGui::GetIO();
    unsigned char* pix;
    io.Fonts->GetTexDataAsRGBA32(&pix, &R.tw, &R.th);
    R.tex = pix;
    // a busy moderation server: chat, cases, a ban, notes, an auto-mod catch
    if (modMode) {
        seedModGuild(u.r.d);
        const std::pair<const char*, int> more[] = {{"Admin", 0xE74C3C},     {"Senior Mod", 0xE67E22},
                                                    {"Helper", 0xF1C40F},    {"Streamer", 0x9B59B6},
                                                    {"Supporter", 0x2ECC71}, {"Events", 0x1ABC9C},
                                                    {"Giveaways", 0x3498DB}, {"Muted", 0}};
        int ri = 200;
        for (const auto& x : more) {
            u.r.d.addRole("1", std::to_string(ri++), x.first, 2, "0");
            u.r.d.guilds["1"].roles.back()["color"] = x.second;
        }
        // enough channels to need scrolling
        for (int k = 1; k <= 40; k++)
            u.r.d.addChannel("1", std::to_string(5000 + k), "room-" + std::to_string(k), 0, "103", 10 + k);
        u.r.cfg.secretSet("bot_token", u.r.d.botToken);
        u.r.call("app.connect");
        u.settle();
        u.r.c->engine().ensureGuild("1");
        u.r.d.addMember("1", "24", "spambot", {"70"});
        u.r.call("setAutomod",
                 jobj({{"gid", "1"}, {"settings", jobj({{"enabled", true}, {"badwords", "darn, heck"}})}}));
        const char* lines[] = {
            "hello everyone!", "anyone up for a game tonight?", "buy cheap stuff at spam.example",
            "oh darn it",      "see you all tomorrow",          "thanks for the help @modguy"};
        int n = 0;
        for (const char* l : lines) {
            u.say(n % 2 ? "22" : "21", l, n % 3 == 2 ? "101" : "100", 600.0 - 90.0 * n);
            n++;
        }
        u.r.call("act", jobj({{"gid", "1"}, {"uid", "21"}, {"kind", "warn"}, {"reason", "spamming links"}}));
        u.r.call("act", jobj({{"gid", "1"},
                              {"uid", "22"},
                              {"kind", "timeout"},
                              {"reason", "calm down"},
                              {"duration", "30m"}}));
        u.say("24", "free gifts at spam.example");
        u.r.call("act", jobj({{"gid", "1"}, {"uid", "24"}, {"kind", "ban"}, {"reason", "spam bot"}}));
        u.r.call("act", jobj({{"gid", "1"},
                              {"uid", "21"},
                              {"kind", "note"},
                              {"note", "Helpful in voice chat, watch the links."}}));
        Engine& e = u.r.c->engine();
        e.store.setGs(
            "1", "module.staff",
            jobj({{"enabled", true},
                  {"items", jarr({jobj({{"role", "50"}, {"level", "helper"}, {"also", "timeout"}})})}}));
        e.store.setGs("1", "module.antinuke",
                      jobj({{"enabled", true}, {"channels", 20}, {"channel", "101"}}));
        e.guard.saveNow("1");
        for (const char* id : {"5001", "5002", "102"}) {
            Json c = e.cache.channel("1", id);
            c["guild_id"] = "1";
            e.dispatch("CHANNEL_DELETE", c);
            e.dispatch("GUILD_AUDIT_LOG_ENTRY_CREATE",
                       jobj({{"guild_id", "1"}, {"user_id", "11"}, {"action_type", 12}, {"target_id", id}}));
        }
        e.guard.stripped("1", jobj({{"id", "11"}, {"username", "modguy"}}), jarr({"50"}));
    } else if (ownerMode) {
        u.r.call("app.activate", jobj({{"key", license::makeKey(orig::kSeed, 1, 2, 0, 500, 0)}}));
        u.r.call("owner.save", jobj({{"key", orig::kSeed}, {"token", u.r.g.token}, {"repo", u.r.g.repo}}));
        u.r.call("owner.keys", jobj({{"role", 0}, {"days", 30}, {"count", 3}}));
        u.r.call("owner.broadcast", jobj({{"title", "Version 11 is here"},
                                          {"body", "A brand new look, all in one program."},
                                          {"kind", "info"}}));
        u.r.call("owner.ban", jobj({{"machine", "VM-3F9A2C71B0D4"}, {"reason", "Resold keys"}}));
    } else {
        u.r.ready();
    }
    if (!ownerMode)
        u.r.call("start");
    u.settle();
    if (modMode && !only.empty() && (only[0] == "music" || only[0] == "levels" || only[0] == "giveaways")) {
        u.band(voice);
        Engine& e = u.r.c->engine();
        Json board = Json::object();
        const std::pair<const char*, int> people[] = {{"alice", 9120}, {"bob", 7450},  {"nova", 5210},
                                                      {"kai", 3980},   {"luna", 2400}, {"rex", 890},
                                                      {"mia", 310}};
        int id = 3000;
        for (const auto& p : people)
            board[std::to_string(id++)] = jarr({p.second, p.first});
        atomicWrite(pathJoin(e.store.dir, "levels.json"), jobj({{"1", board}}).dump());
        e.community.startGiveaway("1", "100", "Discord Nitro (1 month)", 86400 * 2, 1, "", "owner");
        e.community.startGiveaway("1", "100", "Game key", 3600, 2, "", "owner");
        for (const char* uid : {"21", "22", "10"})
            e.community.enter("1", u.member(uid), e.community.giveaways("1").at(0)["id"].asStr());
        e.community.endGiveaway("1", "100", "", "owner");
        if (only[0] == "music") {
            for (const char* t : {"Blue Hour", "City Lights", "Night Radio", "Open Sky"})
                e.music.play("1", "102", {e.music.find(t)});
            sleepMs(6000);
        }
    }
    for (int i = 0; i < (int)Page::Count; i++) {
        Page p = (Page)i;
        std::string k = PageKey(p);
        if (p == Page::Owner && !u.st()["owner"]["visible"].asBool())
            continue;
        if (!only.empty() && std::find(only.begin(), only.end(), k) == only.end())
            continue;
        u.go(p);
        if (ownerMode && p == Page::Owner) {
            for (int tab = 0; tab < 5; tab++) {
                u.click("ow.tab#" + std::to_string(tab));
                u.idle();
                shot(u, R, std::string("owner_tab") + std::to_string(tab));
            }
            continue;
        }
        if (!open.empty()) {
            // "id,id,id" clicks them one after the other
            for (const std::string& id : split(open, ','))
                u.click(id);
            k += "_open";
        }
        shot(u, R, k);
    }
    return 0;
}
