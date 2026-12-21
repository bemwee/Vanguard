// pages.h - one factory per group of pages (each lives in a pages_*.cpp)
#pragma once
#include <memory>
#include "app.h"

namespace vg {
std::unique_ptr<PageBase> MakeRestorePage(Page p);   // Dashboard, Connect, Channels, Members, Verify, Backups, Activity
std::unique_ptr<PageBase> MakeModPage(Page p);       // Moderation, ModTools, Cases, AntiRaid, AutoMod, ModButtons, Slash
std::unique_ptr<PageBase> MakeModulePage(Page p);    // EventLog, AntiNuke, Tickets, Reports, SelfRoles, Replies, Schedule, Names, Bulk, Insights
std::unique_ptr<PageBase> MakeSrvPage(Page p);       // Chat, SrvChannels, SrvMembers, Logs, Database
std::unique_ptr<PageBase> MakeBotPage(Page p);       // Bots, Profile, Presence, Modules, Customize
std::unique_ptr<PageBase> MakeAppPage(Page p);       // Settings, License, News, Updates, Owner
std::unique_ptr<PageBase> MakePage(Page p);          // any page (never null)
}  // namespace vg
