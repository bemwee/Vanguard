// whatsnew.h - what this version added. The Info page lists it with a button that opens the page, and the
// side menu marks those pages with "NEW". Rewrite it for every release (a test compares the version).
#pragma once
#include "app.h"

namespace vg {

struct NewThing {
    // Page::Count = there is no page to open
    Page page;
    const char* title;
    const char* text;
    // marks the page in the side menu
    bool badge;
};

constexpr const char* kNewVersion = "12.2.3";

constexpr NewThing kNewThings[] = {
    {Page::Music, "Music",
     "Songs from your PC and internet radio in a voice channel. In Discord: /play, /queue, /skip and more.",
     true},
    {Page::Levels, "Levels", "Points for chatting, /rank, /leaderboard, and roles as a reward.", true},
    {Page::Giveaways, "Giveaways & Polls",
     "People press a button to take part, and the winners are drawn for you. /giveaway and /poll work too.",
     true},
    {Page::Rooms, "Voice Rooms", "Join the lobby and get a voice channel of your own. It closes by itself.",
     true},
    {Page::License, "Premium",
     "Music, Levels, Giveaways, Voice Rooms, Streamer Mode, Bulk Actions and Insights now need a key. "
     "Protection, moderation and polls stay free.",
     false},
    {Page::SelfRoles, "Pick many roles at once", "Tick as many roles as you like in one list.", false},
    {Page::AutoMod, "Auto Moderation says why",
     "Reports show the rule, the word and the message. Your own server rules are no longer deleted.", false},
};

inline bool IsNew(Page p) {
    for (const NewThing& n : kNewThings)
        if (n.badge && n.page == p)
            return true;
    return false;
}

}  // namespace vg
