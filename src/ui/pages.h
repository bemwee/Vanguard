// pages.h - one factory per group of pages (each lives in a pages_*.cpp)
#pragma once
#include <memory>
#include "app.h"

namespace vg {
// Dashboard, Connect, Channels, Members, Verify, Backups, Activity
std::unique_ptr<PageBase> MakeRestorePage(Page p);
// Moderation, ModTools, Cases, AntiRaid, AutoMod, ModButtons, Slash
std::unique_ptr<PageBase> MakeModPage(Page p);
// EventLog, AntiNuke, Tickets, Reports, SelfRoles, Replies, Schedule, Names, Streamer, Staff, Bulk, Insights
std::unique_ptr<PageBase> MakeModulePage(Page p);
// Music, Levels, Giveaways, Rooms
std::unique_ptr<PageBase> MakeFunPage(Page p);
// Chat, SrvChannels, SrvMembers, Logs, Database
std::unique_ptr<PageBase> MakeSrvPage(Page p);
// Bots, Profile, Presence, Modules, Customize
std::unique_ptr<PageBase> MakeBotPage(Page p);
std::unique_ptr<PageBase> MakeProfilePage();
// Settings, License, News, Updates, Owner
std::unique_ptr<PageBase> MakeAppPage(Page p);
std::unique_ptr<PageBase> MakeInfoPage(Page p);
// any page (never null)
std::unique_ptr<PageBase> MakePage(Page p);
}  // namespace vg
