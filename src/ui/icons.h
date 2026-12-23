// icons.h - procedural line icons drawn with ImDrawList (no icon font needed).
#pragma once
#include "imgui.h"

namespace vg {

enum class Icon {
    None,
    Dashboard,
    Bots,
    Modules,
    Shield,
    Wrench,
    Folder,
    Alert,
    Chat,
    Hash,
    Users,
    List,
    Bolt,
    Buttons,
    Database,
    User,
    Signal,
    Brush,
    Key,
    Crown,
    Mail,
    Gear,
    Close,
    Minus,
    Check,
    Plus,
    Search,
    Copy,
    Download,
    Cpu,
    Memory,
    Clock,
    Server,
    Chevron,
    Arrow,
    Restore,
    Activity,
    Ban,
    Square,
    Play,
    Info,
    Note,
    Pause,
    Skip
};

// `c` is the centre, `size` the icon's box size in pixels.
void DrawIcon(ImDrawList* dl, Icon ic, ImVec2 c, float size, ImU32 col, float thickness = 1.6f);

}  // namespace vg
