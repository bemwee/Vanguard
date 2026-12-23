// premium.h - what needs a Premium key: the heavy moderation modules. The ordinary moderation commands,
// Auto Moderation, Anti-Raid, music and everything for the members are free.
#pragma once
#include <string>
#include <vector>

namespace vg {
namespace premium {

struct Feature {
    // the module's id
    const char* id;
    const char* name;
    const char* about;
    std::vector<const char*> commands;
};

const std::vector<Feature>& features();
bool needs(const std::string& moduleId);
bool needsCommand(const std::string& command);
/// what somebody without a key is told
std::string refusal(const std::string& moduleId);

}  // namespace premium
}  // namespace vg
