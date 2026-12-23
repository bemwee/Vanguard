#include "premium.h"

namespace vg {
namespace premium {

const std::vector<Feature>& features() {
    static const std::vector<Feature> list = {
        {"antinuke",
         "Anti-Nuke",
         "Stops a rogue admin and puts deleted channels, roles and messages back.",
         {"rebuild"}},
        {"eventlog", "Event Log", "What was deleted, edited or changed, and by whom.", {}},
        {"bulk",
         "Bulk Actions",
         "Ban a whole list, or everybody who joined in a raid.",
         {"massban", "cleanjoins"}},
        {"watch", "Watchlist", "Copies what a watched person writes to your team.", {"watch"}},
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
