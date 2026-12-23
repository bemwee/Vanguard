<p align="center"><img src="assets/banner.png" alt="Vanguard: moderate, protect and restore your Discord server" width="100%"></p>

# Vanguard

**A native Windows program to run, moderate and protect your Discord server.**
Restore a server into a new one, moderate with one click or a slash command, and run your own bot. No browser engine, no Python, no Node: one small program.

[📦 Downloads](#-downloads) • [⚡ Highlights](#-highlights) • [🧩 Modules](#-modules) • [⭐ Premium](#-premium) • [📋 Features](#-features) • [🔒 Privacy and security](#-privacy-and-security) • [❓ FAQ](#-faq) • [📜 Legal](#-legal)

> [!WARNING]
> Vanguard is unofficial and is not made or endorsed by Discord. Running a bot on Discord is only allowed as Discord's rules describe. Use it on servers you own or are allowed to moderate, and at your own risk. See the [Terms of Use](TERMS.md).

---

## 📦 Downloads

Download **`Vanguard.exe`** from the **[Releases page](../../releases)**. That is the only official place: copies from other sites can be changed or contain malware. Every release has a SHA-256 checksum next to the file.

There is **no installer and nothing to install**. Windows 10 (1903 or newer) or Windows 11, 64-bit. No administrator rights needed.

1. Download `Vanguard.exe` from the latest release and put it in a folder of its own.
2. Double-click it. Windows SmartScreen may warn the first time because the file isn't code-signed: **More info → Run anyway**.
3. Open the **Connect** page, paste your bot token and press **Start bot**.

To check your download, in PowerShell:

```powershell
(Get-FileHash -Algorithm SHA256 .\Vanguard.exe).Hash
```

Compare the result with the checksum in the release notes.

**Updating:** Vanguard tells you when a new version is out and installs it after checking the owner's digital signature. Or just replace the old `Vanguard.exe` with the new one: your settings stay (they live in `%APPDATA%\VanguardRestore`). Close the old one first; only one copy can run at a time.

> The source code in this repository is here so you can **read and audit** what the program does. Builds are published as release downloads.

### Make a bot (once)
1. Open the [Discord Developer Portal](https://discord.com/developers/applications), create an application and add a bot.
2. In **Bot**, switch on **Server Members Intent** and **Message Content Intent**, then copy the token.
3. In **OAuth2 → URL Generator**, tick the scopes `bot` and `applications.commands`, give the bot the permissions you want it to use, and open the link to invite it to your server. Put the bot's role **above** the roles of the people it should be able to moderate.

---

## ⚡ Highlights

* 🪶 **One native program.** Written in C++, drawn with Direct3D 11. Nothing else needs to be installed.
* 🛡️ **Moderation that stays out of your way:** warn, timeout, kick, ban, soft-ban and temp-ban with numbered cases, notes, templates and a live message feed.
* 🤖 **Auto Moderation** for bad words, invites, links, scams, spam, mass mentions, caps, emoji and more. It also checks edited messages.
* 🚨 **Anti-Raid and Anti-Nuke:** raid mode, lockdown that remembers (even after a restart), and a guard against rogue admins that takes their roles and puts deleted channels back, messages included.
* 🎫 **Tickets, reports, suggestions, verify button, self-roles, event log** and a dozen more modules, each with its own page.
* ⌨️ **65 slash commands** plus right-click commands, only shown to people allowed to use them.
* 🎵 **Music:** your own songs and internet radio in a voice channel, with a queue, `/play` that suggests titles while you type, and a player in the window.
* 🎉 **Levels, giveaways, polls and voice rooms** that open when somebody needs one.
* 🎥 **Streamer Mode:** press *Go live* and your server gets a card with your stream's picture and a Watch button. All your links fit in one card too.
* 🔄 **Restore a server** into a new one: channels, roles, members who verified, and saved copies.
* 🔒 **Private:** no telemetry, no accounts, no server of ours. Your token stays on your PC, encrypted with your Windows account.

---

## 🧩 Modules

Every module is **off until you switch it on**, has its own page, and can be set up without typing a command. Modules marked ⭐ need [Premium](#-premium); everything else is free.

| Module | What it does |
| --- | --- |
| **Anti-Nuke** ⭐ | an admin who deletes, bans or kicks too much in a short time loses their roles (or is kicked or banned) and the owner is told. Then the deleted categories, channels and roles are made again, with their permissions and their last messages. `/rebuild` does it by hand |
| **Your account** | optional: continue with Discord (Google comes later), and your name and picture show at the top. Your password is never seen, and nothing but the name and picture is kept |
| **Looks** | 18 colour themes in three shapes (classic, round, square). The top bar and the icon follow the theme |
| **Staff Levels** | each of your staff roles gets a level: helpers get the harmless commands, higher levels get kick, ban and the rest. Staff who type `!help` get a private list of their own commands |
| **Event Log** ⭐ | posts deleted and edited messages, joins, leaves, role, channel, ban and voice changes to a private channel |
| **Bulk Actions** ⭐ | ban a list of IDs, clean up everyone who joined in the last minutes, mute or move people in voice (the voice commands such as `/vmute` are free) |
| **Tickets** | a button opens a private channel for the member and your staff; closing it saves a transcript |
| **Reports and suggestions** | `/report`, right-click → *Report message*, `/suggest` with votes; your team gets a card with action buttons |
| **Verify button, self-roles, keep roles** | a button to get in, buttons to pick roles, and roles that come back when someone rejoins. Roles with moderator powers are always refused |
| **Auto replies and tags** | answer common questions; saved texts with `/tag` |
| **Scheduled, sticky, auto clean-up** | repeated messages, a message that stays at the bottom, channels that empty themselves |
| **Streamer Mode** | a live post for Twitch, YouTube, Kick, TikTok or any other link (`/live`, `/offline`), one card with all your links (`/links`), and single links as cards. Hiding your keys and folders in the window while you stream is free (Settings) |
| **Music** | plays songs from a folder on your PC and MP3 radio stations. `/play /queue /skip /pause /resume /stop /volume /loop /shuffle /leave`; you decide who may use them. YouTube and Spotify don't allow bots to play their music, so they are not supported |
| **Levels** | points for chatting, a leaderboard, `/rank`, and roles as a reward |
| **Giveaways** | `/giveaway` with a button to take part, fair draws and re-rolls |
| **Polls** | `/poll` makes a real Discord poll |
| **Voice Rooms** | whoever joins the lobby gets a voice channel of their own; it disappears when it is empty |
| **Name filter** | fixes rude or "!!!" names |
| **Watchlist** ⭐ | copies what a watched person writes to your team |
| **Insights** ⭐ | who on your team did how much, what happens most, who keeps coming up |

---

## ⭐ Premium

A Premium key switches on **Anti-Nuke with rebuild, Event Log, Bulk Actions, Watchlist and Insights**. You enter it once on the **License** page.

**Free for everyone:** moderation, cases, Auto Moderation, Anti-Raid, tickets, reports, staff levels, restore, music, Streamer Mode, levels, giveaways, polls and voice rooms.

A key is a one-time purchase, not a subscription (see the [Terms](TERMS.md), section 5). When it runs out, the Premium modules stop, **Anti-Nuke included**, and your settings are kept. The Dashboard warns you when a server is no longer protected. A key can be made for one computer: the seller then asks for the ID on your License page, and the key works on that PC only.

---

## 📋 Features

### 🛠️ Moderation
* Warn, timeout, remove timeout, kick, ban, temp-ban, soft-ban, unban, nickname, role, notes, clear warnings, each with a reason, templates and an optional message to the person.
* **Cases:** every action gets a number. Search, filter, revoke, edit the reason (`/reason`), export as CSV.
* **Moderation feed:** live messages with search and filters; delete or moderate from the message.
* **Mod Tools:** look up a person, purge messages (all, people only, bots only, one person, links, invites, files, embeds, containing text), lock and unlock channels, slowmode, lockdown, raid mode.
* **Mod Buttons:** post a panel of buttons for your moderators, with the Discord permissions it really checks.
* **Slash commands:** `/warn /timeout /kick /ban /purge /lock /lockdown /raidmode /case /reason /snipe /say /massban /cleanjoins /vmute /vmove` and more; `/help` shows only what you can use.

### 🤖 Auto Moderation
Bad words (with sneaky spellings and `word*`), Discord invites, links with an allow-list, scam and look-alike links, hidden links, spam, repeated messages, mass mentions, @everyone, caps, emoji spam, walls of text, spoiler spam, glitch text and dangerous file types. Strikes climb a ladder: delete → warn → timeout → kick → ban, and fade over time.

### 🚨 Anti-Raid
Join-rate detection, new-account checks, raid mode with auto-end, lockdown of every channel that restores exactly what each channel had before, and a welcome, leave message and auto-role.

### 🔄 Restore
Copy channels, categories, roles and permissions into a new server; bring members back with the verify link; keep saved copies. A dry-run mode shows what would happen first.

### 🧰 Everything else
Chat and embeds from the panel, Rich Presence for the bot, a bot profile editor with live preview (picture, banner, tags, status, and a different look per server), several bots in one list, an activity log, message archive, a database page with backups, themes and colours, News from the owner, and updates.

---

## 🔒 Privacy and security

* **Your data stays on your computer.** There is no Vanguard server. We never receive your token, messages, members or files.
* **No telemetry.** No analytics, no advertising, no tracking.
* **Tokens are encrypted** with your Windows account (DPAPI) and only sent to Discord.
* **No AI.** Auto Moderation uses rules you set. No message goes to an AI service.
* **No cloud storage, no uploads to us, no subscriptions.** Premium keys are paid: a one-time purchase from the seller, outside the program, with a 14-day refund (see the [Terms](TERMS.md), section 5).
* **It does save data on your PC**, including messages from your server, so features like the event log work. You can delete it at any time.
* **Only two outside companies are contacted:** Discord (to run the bot) and GitHub (for updates, News and the revocation list). Google is contacted only if you choose to sign in with it, and a radio station only while you play it.
* **Updates are signed.** A downloaded update is installed only if it carries the owner's Ed25519 signature.
* **The computer ID** used for licences is an anonymous one-way hash. Vanguard never sends it anywhere; you only give it to the seller if you want a key made for your PC.

Read the full [Privacy Policy](PRIVACY.md). Found a security problem? Report it privately, see [SECURITY.md](SECURITY.md).

---

## ❓ FAQ

**Can I get banned for using Vanguard?**
Vanguard uses Discord's official bot interface, the way any bot does. Follow Discord's rules, don't mass-add people without consent, and don't use it to spam or harass.

**Is my token safe?**
It is stored encrypted on your PC and sent only to Discord. Never paste it anywhere else, and if you ever shared it, reset it in the Developer Portal right away.

**The new commands aren't showing in Discord.**
Open **Slash Commands** and press **Register with Discord**. Discord can take a minute to show them.

**A module says the bot can't do something.**
Check the bot's permissions and that its role is higher than the people or roles it should act on.

**Windows says "protected your PC".**
The program isn't code-signed. Compare the checksum with the one in the release notes, then use **More info → Run anyway**.

**The bot joins the voice channel but I hear nothing.**
Somebody has to be in the channel: the music waits while nobody listens. If it can't connect at all, a firewall may be blocking UDP for Vanguard. Stage channels are not supported.

**Which songs can I play?**
The files in the folder you choose (mp3, wav, flac, m4a, wma and whatever else your Windows can play) and MP3 radio stations. Only play music you have the right to play in your server.

**Does it run on Linux or macOS?**
No. Vanguard is Windows-only.

**Where are my files?**
`%APPDATA%\VanguardRestore`. Paste that into the Explorer address bar.

**I found a bug.**
Open an [issue](../../issues) and describe what you clicked. Don't post tokens. If the program crashed, `crash.txt` in the data folder is useful; read it first and remove anything private.

---

## 📜 Legal

* [Privacy Policy](PRIVACY.md)
* [Terms of Use](TERMS.md)
* [Security policy](SECURITY.md)
* [Notice for your server members](SERVER_NOTICE.md): a text to copy into your rules channel
* Third-party code and fonts keep their own licences: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
* Discord's name, logo and artwork belong to Discord Inc.
* The source is public so you can read it. All rights reserved, see the [Terms of Use](TERMS.md), section 12.

**Vanguard is not a crisis service.** If someone may hurt themselves, get a person involved: call your local emergency number, or find a free helpline at <https://findahelpline.com>.
