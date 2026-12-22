// pages_profile.cpp - the bot's own profile: how it looks everywhere, its status, and how it looks in one
// server. The card on the left shows every change before it is saved.
#include <algorithm>
#include <cmath>
#include "pagekit.h"
#include "pages.h"
#include "picture.h"

namespace vg {
namespace {
using namespace pg;

struct Dot {
    const char* key;
    const char* name;
    ImU32 colour;
};

// Discord's own colours, whatever the theme is
const Dot kDots[] = {{"online", "Online", IM_COL32(35, 165, 90, 255)},
                     {"idle", "Idle", IM_COL32(240, 178, 50, 255)},
                     {"dnd", "Do not disturb", IM_COL32(242, 63, 67, 255)},
                     {"invisible", "Invisible", IM_COL32(128, 132, 142, 255)}};

/// a moon for idle, a bar for do not disturb, a ring for invisible; `back` is the colour behind it
void DrawDot(ImDrawList* dl, ImVec2 c, float r, const std::string& status, ImU32 back) {
    const Dot* d = &kDots[0];
    for (const Dot& x : kDots)
        if (status == x.key)
            d = &x;
    dl->AddCircleFilled(c, r, Fade(d->colour), 24);
    if (status == "idle")
        dl->AddCircleFilled(ImVec2(c.x - r * .4f, c.y - r * .4f), r * .72f, Fade(back), 24);
    else if (status == "dnd")
        dl->AddRectFilled(ImVec2(c.x - r * .6f, c.y - r * .2f), ImVec2(c.x + r * .6f, c.y + r * .2f),
                          Fade(back), r * .2f);
    else if (status == "invisible")
        dl->AddCircleFilled(c, r * .5f, Fade(back), 20);
}

/// a picture from Discord, or one that was just chosen
struct Image {
    std::string file, key;

    void Set(const std::string& base64, const std::string& hash) {
        file.clear();
        base64Decode(base64, file);
        key = file.empty() ? "" : hash + "|" + std::to_string(file.size());
    }
};

/// what will happen to a picture when "Save" is pressed
struct Choice {
    Image image;
    std::string data, name;
    bool remove = false;

    void Clear() { *this = Choice(); }

    void AddTo(Json& p, const char* key) const {
        if (remove)
            p[key] = Json();
        else if (!data.empty())
            p[key] = data;
    }

    void Pick(App& a, const char* title) {
        std::string path = a.PickFile(title, "*.png;*.jpg;*.jpeg;*.gif"), bin, type;
        if (path.empty())
            return;
        if (!readFile(path, bin) || bin.empty()) {
            Toast("I couldn't read that file.", false);
            return;
        }
        if (bin.size() > 8u * 1024u * 1024u) {
            Toast("That picture is over 8 MB.", false);
            return;
        }
        if (bin.compare(0, 4, "\x89PNG") == 0)
            type = "image/png";
        else if (bin.compare(0, 2, "\xFF\xD8") == 0)
            type = "image/jpeg";
        else if (bin.compare(0, 3, "GIF") == 0)
            type = "image/gif";
        else {
            Toast("Pick a PNG, JPG or GIF picture.", false);
            return;
        }
        static int count = 0;
        remove = false;
        name = baseName(path);
        data = "data:" + type + ";base64," + base64Encode(bin);
        image.file = std::move(bin);
        image.key = "chosen" + std::to_string(++count);
    }
};

/// everything on the profile card
struct Look {
    std::string place, name, handle, about, status, doing;
    std::vector<std::string> tags;
    const Image* picture = nullptr;
    const Image* banner = nullptr;
};

std::vector<std::string> SplitTags(const std::string& s) {
    std::vector<std::string> out;
    for (const std::string& t : split(s, ','))
        if (!trim(t).empty())
            out.push_back(trim(t));
    return out;
}

ImTextureID TextureOf(App& a, const std::string& place, const Image* i, int w, int h) {
    return i ? Picture(a, place, i->key, w, h, [i] { return i->file; }) : 0;
}

/// the card people see when they click the bot in Discord
void DrawCard(App& a, const Look& k) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = std::min(ui::Avail(), 420.f), bannerH = std::floor(w * .4f), r = 42.f, pad = 20.f;
    const float textW = w - pad * 2.f, round = Corner(12.f);
    const ImU32 back = col::bg;
    // the background comes last, when the height is known, but has to be behind everything
    ImDrawListSplitter layers;
    layers.Split(dl, 2);
    layers.SetCurrentChannel(dl, 1);
    ImVec2 bannerEnd(p.x + w, p.y + bannerH);
    if (ImTextureID tex = TextureOf(a, k.place + ".banner", k.banner, 840, 336))
        dl->AddImageRounded(tex, p, bannerEnd, ImVec2(0, 0), ImVec2(1, 1), Fade(IM_COL32_WHITE), round,
                            ImDrawFlags_RoundCornersTop);
    else
        dl->AddRectFilled(p, bannerEnd, Fade(col::accentDim), round, ImDrawFlags_RoundCornersTop);
    const ImVec2 c(p.x + pad + r, bannerEnd.y);
    dl->AddCircleFilled(c, r + 6.f, Fade(back), 40);
    if (ImTextureID tex = TextureOf(a, k.place + ".picture", k.picture, 168, 168))
        dl->AddImageRounded(tex, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), ImVec2(0, 0),
                            ImVec2(1, 1), Fade(IM_COL32_WHITE), r);
    else
        Avatar(dl, c, r, col::accent, Initial(k.name).c_str());
    const ImVec2 dot(c.x + r * .72f, c.y + r * .72f);
    dl->AddCircleFilled(dot, 15.f, Fade(back), 28);
    DrawDot(dl, dot, 10.f, k.status, back);

    float y = bannerEnd.y + r + 16.f;
    const float x = p.x + pad;
    auto line = [&](ImFont* f, const std::string& s, ImU32 colour, float gap) {
        ImVec2 size = f->CalcTextSizeA(f->FontSize, FLT_MAX, textW, s.c_str());
        NoteSeen(s);
        dl->AddText(f, f->FontSize, ImVec2(x, y), Fade(colour), s.c_str(), nullptr, textW);
        y += size.y + gap;
    };
    line(F.mid, Fit(F.mid, k.name, textW), col::text, 2.f);
    line(F.small, k.handle, col::textDim, 8.f);
    if (!k.doing.empty())
        line(F.body, k.doing, col::text, 8.f);
    if (!trim(k.about).empty()) {
        dl->AddLine(ImVec2(x, y + 2.f), ImVec2(x + textW, y + 2.f), Fade(col::border));
        y += 14.f;
        line(F.small, "About me", col::textMute, 4.f);
        line(F.body, k.about, col::textDim, 10.f);
    }
    float tx = x;
    for (const std::string& t : k.tags) {
        float tw = std::min(textW, TextSz(F.small, t.c_str()).x + 18.f);
        if (tx > x && tx + tw > x + textW) {
            tx = x;
            y += 30.f;
        }
        ImVec2 mn(tx, y), mx(tx + tw, y + 24.f);
        dl->AddRectFilled(mn, mx, Fade(col::cardHi), Corner(8.f));
        TxtC(dl, F.small, mn, mx, Fade(col::text), Fit(F.small, t, tw - 10.f).c_str());
        tx += tw + 6.f;
    }
    if (!k.tags.empty())
        y += 30.f;
    y += 10.f;
    layers.SetCurrentChannel(dl, 0);
    dl->AddRectFilled(p, ImVec2(p.x + w, y), Fade(back), round);
    layers.Merge(dl);
    dl->AddRect(p, ImVec2(p.x + w, y), Fade(col::border), round, 0, 1.f);
    ImGui::Dummy(ImVec2(w, y - p.y));
}

/// one picture: what happens to it, and the buttons
void PictureRow(App& a, const std::string& id, const char* what, Choice& c, bool has, const char* none) {
    std::string w = what;
    ui::Text(c.remove          ? "The " + w + " is taken off when you save"
             : !c.name.empty() ? "New " + w + ": " + c.name
             : has             ? "Keeping the current " + w
                               : std::string(none),
             c.remove         ? col::warn
             : c.name.empty() ? col::textMute
                              : col::good);
    ui::Gap(4.f);
    if (ui::Btn((id + ".choose").c_str(), ("Choose a " + w + "...").c_str(), Icon::Plus))
        c.Pick(a, ("Choose a " + w).c_str());
    if (c.remove || !c.name.empty()) {
        ImGui::SameLine(0.f, 8.f);
        if (ui::Btn((id + ".forget").c_str(), "Forget my choice", Icon::Close, BtnStyle::Ghost))
            c.Clear();
    } else if (has) {
        ImGui::SameLine(0.f, 8.f);
        if (ui::Btn((id + ".remove").c_str(), "Remove", Icon::Close, BtnStyle::Ghost))
            c.remove = true;
    }
}

struct Profile : PageBase {
    Fetch prof, status, guilds, server;
    long long rev = 0, serverRev = 0;

    // everywhere
    std::string shown;
    std::string name, about, tags;
    Image picture, banner;
    Choice newPicture, newBanner;
    Draft st;

    // in one server
    std::string gid, serverShown, nick;
    Image serverPicture, serverBanner;
    Choice newServerPicture, newServerBanner;

    void Show(App&) override {
        for (Fetch* f : {&prof, &status, &guilds, &server})
            f->Reset();
        shown.clear();
        serverShown.clear();
        st.Clear();
        for (Choice* c : {&newPicture, &newBanner, &newServerPicture, &newServerBanner})
            c->Clear();
    }

    void Draw(App& a) override {
        ui::Title("Profile",
                  "How your bot looks in Discord. The preview shows your changes before you save them.");
        a.BotButton();
        ui::Gap(10.f);
        const std::string bot =
            std::to_string(a.St()["connected"].asBool()) + "|" + a.St()["bot_name"].asStr();
        prof.Ensure(a, "profile", Json::object(), bot + "|" + std::to_string(rev));
        if (!prof.loaded() || !prof.error().empty()) {
            ui::Callout(prof.error().empty() ? "Loading..."
                                             : "Connect your bot first (Connect page) to edit its profile.",
                        0);
            if (!prof.loading() && ui::Btn("pf.connect", "Go to Connect", Icon::Arrow, BtnStyle::Ghost))
                a.GoTo(Page::Connect);
            return;
        }
        status.Ensure(a, "botStatus", Json::object(), "once");
        guilds.Ensure(a, "guilds", Json::object(), bot);
        if (status.loaded() && !st.loaded)
            st.Set(status.data()["cfg"]);
        const Json& d = prof.data();
        if (shown != prof.b->doneKey) {
            shown = prof.b->doneKey;
            name = d["name"].asStr();
            about = d["description"].asStr();
            tags.clear();
            for (const Json& t : d["tags"].arr())
                tags += (tags.empty() ? "" : ", ") + t.asStr();
            picture.Set(d["avatar_image"].asStr(), d["id"].asStr() + d["avatar"].asStr());
            banner.Set(d["banner_image"].asStr(), d["id"].asStr() + d["banner"].asStr());
        }
        ui::Callout(
            "Signed in as " + d["name"].asStr() + " - in " + Plural(d["guilds"].asInt(), "server") + ".", 3);
        ui::Gap(14.f);
        std::vector<float> w = ui::Columns(2, 16.f);
        ui::ColumnBegin(w[0]);
        if (ui::CardBegin("pf.preview", "Preview"))
            DrawCard(a, Everywhere(d));
        ui::CardEnd();
        ui::Gap(14.f);
        StatusCard(a);
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 16.f);
        ui::ColumnBegin(w[1]);
        if (ui::CardBegin("pf.pic", "Pictures",
                          "PNG, JPG or GIF, under 8 MB. A banner looks best at 680 x 240 or bigger.")) {
            PictureRow(a, "pf", "picture", newPicture, !d["avatar"].asStr().empty(), "No picture yet");
            ui::Gap(12.f);
            PictureRow(a, "pf.banner", "banner", newBanner, !d["banner"].asStr().empty(), "No banner yet");
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::CardBegin("pf.details", "Details")) {
            ui::Input("pf.name", "Bot name", name, "", 0.f);
            ui::Note("Discord limits how often a name can change (twice an hour).", col::textMute);
            ui::Gap(8.f);
            ui::InputMulti("pf.about", "About me", about, 90.f);
            ui::Gap(8.f);
            ui::Input("pf.tags", "Tags", tags, "moderation, security, fun");
            ui::Note("Up to 5, with a comma between them. Shown on the bot's profile card.", col::textMute);
        }
        ui::CardEnd();
        ui::Gap(14.f);
        if (ui::Btn("pf.save", "Save changes", Icon::Check))
            Save(a, d);
        ui::ColumnEnd();
        ui::Gap(14.f);
        ServerCard(a, d);
    }

    static const Image* Shown(const Choice& c, const Image& now) {
        return c.remove ? nullptr : c.image.key.empty() ? &now : &c.image;
    }

    std::string Doing() {
        std::string type = st.S("type"), text = trim(st.S("text"));
        int i = IndexOf(BotDoing(), type);
        if (text.empty() || type == "none" || i < 0)
            return "";
        return type == "custom" ? text : BotDoing()[(size_t)i].second + " " + text;
    }

    Look Everywhere(const Json& d) {
        Look k;
        k.place = "bot";
        k.name = trim(name).empty() ? d["name"].asStr() : trim(name);
        k.handle = "App  -  ID " + ui::Private(d["id"].asStr());
        k.about = about;
        k.tags = SplitTags(tags);
        k.status = st.S("status");
        k.doing = Doing();
        k.picture = Shown(newPicture, picture);
        k.banner = Shown(newBanner, banner);
        return k;
    }

    void StatusCard(App& a) {
        if (ui::CardBegin("pf.status", "Status", "The dot next to your bot, and what it is doing.") &&
            st.loaded) {
            float gap = 8.f, tw = std::floor((ui::Avail() - gap) / 2.f);
            for (int i = 0; i < 4; i++) {
                if (i % 2)
                    ImGui::SameLine(0.f, gap);
                if (DotTile(kDots[i], tw, st.S("status") == kDots[i].key)) {
                    st.At("status") = kDots[i].key;
                    Apply(a);
                }
                if (i == 1)
                    ui::Nudge(gap);
            }
            ui::Gap(10.f);
            DPick(st, "pf", "type", "Doing", BotDoing(), 260.f);
            if (st.S("type") != "none") {
                ui::Gap(8.f);
                DText(st, "pf", "text", "Text", "what the bot is doing");
            }
            if (st.S("type") == "streaming") {
                ui::Gap(8.f);
                DText(st, "pf", "url", "Stream link", "https://twitch.tv/yourname");
            }
            ui::Gap(10.f);
            if (ui::Btn("pf.apply", "Apply status", Icon::Check))
                Apply(a);
            if (a.St()["engine"]["gateway"].asStr() != "online")
                ui::Note("Your bot is offline right now. People see this once it is online.", col::warn);
        }
        ui::CardEnd();
    }

    static bool DotTile(const Dot& d, float w, bool on) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 mn = ImGui::GetCursorScreenPos(), mx(mn.x + w, mn.y + 44.f);
        std::string id = std::string("pf.dot.") + d.key;
        bool hov = false;
        ImGui::PushID(id.c_str());
        bool clicked = Hit("##dot", mn, mx, &hov);
        ImGui::PopID();
        DebugPoints()[id] = ImVec2((mn.x + mx.x) * .5f, (mn.y + mx.y) * .5f);
        ImU32 fill = hov ? col::cardHi : col::bg;
        dl->AddRectFilled(mn, mx, Fade(fill), Corner(10.f));
        dl->AddRect(mn, mx, Fade(on ? d.colour : col::border), Corner(10.f), 0, on ? 2.f : 1.f);
        float cy = (mn.y + mx.y) * .5f;
        DrawDot(dl, ImVec2(mn.x + 22.f, cy), 8.f, d.key, fill);
        Txt(dl, F.body, ImVec2(mn.x + 40.f, cy - F.body->FontSize * .5f), Fade(col::text),
            Fit(F.body, d.name, w - 48.f).c_str());
        return clicked && !on;
    }

    void Apply(App& a) { a.Do("setBotStatus", st.v); }

    void Save(App& a, const Json& d) {
        Json p = Json::object();
        std::string n = trim(name);
        if (!n.empty() && n != d["name"].asStr())
            p["username"] = n;
        if (about != d["description"].asStr())
            p["description"] = about;
        Json t = Json::array();
        for (const std::string& x : SplitTags(tags))
            t.push(x);
        if (t.dump() != d["tags"].dump())
            p["tags"] = t;
        newPicture.AddTo(p, "avatar");
        newBanner.AddTo(p, "banner");
        if (p.size() == 0) {
            Toast("Nothing to change.", true);
            return;
        }
        a.Do("profileSet", p, [this](const Json&) {
            newPicture.Clear();
            newBanner.Clear();
            rev++;
            serverRev++;
        });
    }

    // In one server
    void ServerCard(App& a, const Json& d) {
        if (!ui::CardBegin(
                "pf.server", "In one server",
                "A different nickname, picture or banner in one server. Everywhere else stays the same.") ||
            !guilds.loaded() || guilds.data().size() == 0) {
            if (guilds.loaded())
                ui::Note("Your bot isn't in a server yet.", col::textMute);
            ui::CardEnd();
            return;
        }
        std::vector<std::string> names;
        int at = 0;
        const std::vector<Json>& all = guilds.data().arr();
        for (size_t i = 0; i < all.size(); i++) {
            names.push_back(all[i]["name"].asStr());
            if (all[i]["id"].text() == gid)
                at = (int)i;
        }
        ui::Select("pf.sv", "Server", at, names, 320.f);
        if (gid != all[(size_t)at]["id"].text()) {
            gid = all[(size_t)at]["id"].text();
            newServerPicture.Clear();
            newServerBanner.Clear();
        }
        ui::Gap(12.f);
        std::string key = gid + "|" + std::to_string(serverRev);
        server.Ensure(a, "profileServer", jobj({{"gid", gid}}), key);
        if (!server.Ready(key)) {
            ui::Note(server.error().empty() ? "Loading..." : server.error(), col::textMute);
            ui::CardEnd();
            return;
        }
        const Json& s = server.data();
        if (serverShown != key) {
            serverShown = key;
            nick = s["nick"].asStr();
            serverPicture.Set(s["avatar_image"].asStr(), gid + s["avatar"].asStr());
            serverBanner.Set(s["banner_image"].asStr(), gid + s["banner"].asStr());
        }
        Look k = Everywhere(d);
        k.place = "server";
        if (!trim(nick).empty())
            k.name = trim(nick);
        // without one of its own, the server shows the normal picture
        const Image* own = Shown(newServerPicture, serverPicture);
        if (own && !own->key.empty())
            k.picture = own;
        own = Shown(newServerBanner, serverBanner);
        if (own && !own->key.empty())
            k.banner = own;
        std::vector<float> w = ui::Columns(2, 24.f);
        ui::ColumnBegin(w[0]);
        DrawCard(a, k);
        ui::ColumnEnd();
        ImGui::SameLine(0.f, 24.f);
        ui::ColumnBegin(w[1]);
        ui::Input("pf.sv.nick", "Nickname here", nick, d["name"].asStr().c_str());
        ui::Note("Leave it empty to use the bot's normal name.", col::textMute);
        ui::Gap(10.f);
        PictureRow(a, "pf.sv.pic", "picture", newServerPicture, !s["avatar"].asStr().empty(),
                   "Same picture as everywhere");
        ui::Gap(12.f);
        PictureRow(a, "pf.sv.banner", "banner", newServerBanner, !s["banner"].asStr().empty(),
                   "Same banner as everywhere");
        ui::Gap(14.f);
        if (ui::Btn("pf.sv.save", "Save for this server", Icon::Check))
            SaveServer(a, s);
        ui::ColumnEnd();
        ui::CardEnd();
    }

    void SaveServer(App& a, const Json& s) {
        Json p = Json::object();
        if (trim(nick) != s["nick"].asStr())
            p["nick"] = trim(nick);
        newServerPicture.AddTo(p, "avatar");
        newServerBanner.AddTo(p, "banner");
        if (p.size() == 0) {
            Toast("Nothing to change.", true);
            return;
        }
        p["gid"] = gid;
        a.Do("profileServerSet", p, [this](const Json&) {
            newServerPicture.Clear();
            newServerBanner.Clear();
            serverRev++;
        });
    }
};
}  // namespace

std::unique_ptr<PageBase> MakeProfilePage() {
    return std::make_unique<Profile>();
}

}  // namespace vg
