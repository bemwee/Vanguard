#include "premium.h"

namespace vg {
namespace premium {

const std::vector<Feature>& features() {
    static const std::vector<Feature> list = {
        {"music",
         "Music",
         "Your songs and internet radio in voice channels.",
         {"play", "queue", "skip", "pause", "resume", "stop", "volume", "loop", "shuffle", "leave"}},
        {"levels", "Levels", "Points, a leaderboard and roles as a reward.", {"rank", "leaderboard"}},
        {"giveaways",
         "Giveaways",
         "A button to take part and fair draws. Polls are free.",
         {"giveaway", "giveaway-end", "giveaway-reroll"}},
        {"rooms", "Voice Rooms", "Everybody can open a voice channel of their own.", {}},
        {"streamer",
         "Streamer Mode",
         "Live posts and link cards. Hiding private things on your screen is free.",
         {"live", "offline", "links"}},
        {"bulk",
         "Bulk Actions",
         "Ban a whole list, or everybody who joined in a raid.",
         {"massban", "cleanjoins"}},
        {"insights", "Insights", "Who moderates how much, and who causes trouble.", {"modstats"}}};
    return list;
}

static const Feature* find(const std::string& id) {
    for (const Feature& f : features())
        if (id == f.id)
            return &f;
    return nullptr;
}

bool needs(const std::string& id) {
    return find(id) != nullptr;
}

bool needsCommand(const std::string& command) {
    for (const Feature& f : features())
        for (const char* c : f.commands)
            if (command == c)
                return true;
    return false;
}

std::string refusal(const std::string& id) {
    const Feature* f = find(id);
    return std::string(f ? f->name : "This") +
           " needs Vanguard Premium. The owner of the bot can enter a key on the License page.";
}

}  // namespace premium
}  // namespace vg
