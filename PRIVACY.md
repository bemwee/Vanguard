# Vanguard Privacy Policy

*Last updated: 23 December 2026 (applies to Vanguard 12.0.0 and newer; section 12 needs 12.2.0; music, levels, giveaways and voice rooms need 12.2.3)*

**The short version:** Vanguard runs on **your own computer**. The people who made it do not run a server for it, so we never receive your bot token, your messages, your members or your files. Everything below is about what the program does on your PC and which internet addresses it talks to.

| Question | Answer |
| --- | --- |
| Does the program send your data to its makers? | **No.** We have no server, and nothing is sent to us |
| Do we get data if you **buy a key**? | **Yes**, what is needed for the sale (section 7) |
| Does Vanguard store data? | **Yes, on your own PC**, including messages and member data from your Discord server (section 2) |
| Which other companies does the program contact? | **Discord and GitHub** (section 3), **Google** only if you press "Continue with Google" (section 12), and a **radio station** only while you play it |
| Do I have to sign in? | **No.** Signing in with Discord or Google is optional and only shows your name and picture (section 12) |
| Does Vanguard use AI? | **No** (section 4) |
| Are files uploaded to cloud storage? | **No.** There is no cloud storage and no storage bucket (section 5) |
| Is data sold, or used for advertising? | **No, never** |
| Does Vanguard cost money? | **Premium keys are paid**: a one-time payment, no subscription. You pay the seller directly (on Discord, by crypto or gift card), not inside the program. See section 7 and the [Terms](TERMS.md), section 5 |

## 1. Who is responsible

Vanguard is published at <https://github.com/bemwee/Vanguard>. Because the program runs only on your computer, **you** are the one who decides what happens with the data it handles (for example the messages of your Discord server). If you run a bot for other people, you are responsible to them for it, and Discord's rules and the law where you live apply to you.

For the data we receive when you buy a key (section 7), **we** are responsible. To reach us about it, write to us in the same place where you bought the key.

Questions about this policy: open an issue at <https://github.com/bemwee/Vanguard/issues>. Never put a token, a key or private data in an issue.

## 2. What is stored on your computer

Everything is kept in one folder, `%APPDATA%\VanguardRestore` (paste that into the Explorer address bar to open it). Nothing in it is sent to us.

| What | Why |
| --- | --- |
| Bot token(s), the OAuth client secret | to log the bot in. Encrypted with your Windows account (DPAPI), so another Windows user on the same PC can't read them from the file. If Windows can't encrypt on your PC, they are saved without encryption, so keep the data folder private |
| Settings, server settings, module settings | so Vanguard remembers how you set it up |
| Cases (warnings, timeouts, kicks, bans), notes, the action log | the moderation history you asked it to keep |
| Message archive (`messages.jsonl`) | the Moderation page, "deleted message" views, the Event Log and `/snipe`. It holds the text, the attachment links and the author's name and profile-picture code of messages the bot could see. With Anti-Nuke on, it also reads the latest messages from before it was switched on, and when a deleted channel is rebuilt, its messages are posted there again with the name and picture of the author. The archive is capped in size and the oldest messages are dropped |
| Saved server layouts (`guard\`), only for servers with Anti-Nuke on | to put channels and roles back after an attack: names, settings and permissions of channels and roles, what was deleted and by whom, who had a deleted role, and the roles taken from someone. Deleted items drop off the list after 30 days |
| Ticket transcripts (`transcripts\`) | a text copy of a ticket when it is closed. The last part of it is also posted in the Discord channel you chose for ticket notices |
| "Keep roles" memory, watchlist, scheduled-message timers | so those modules work after a restart |
| Levels (`levels.json`): user ID, username and points of members who write in the server | the Levels module, only while it is on. "Start again from zero" on its page deletes them |
| Giveaways: who took part and who won (user IDs); voice rooms that are open | so they go on after a restart. The last 50 giveaways are kept |
| Your music folder's path, saved stations, volume | the Music page |
| Saved copies of servers (restore feature) | the server copies you made |
| Members who verified (OAuth tokens) | only if you use the verify/restore-members feature. Encrypted like the bot token |
| `crash.txt` | written only if the program crashes, so you have something to send when you ask for help |
| Your name, account ID and profile picture (`account.json`, `account_*.img`) | only if you sign in with Discord or Google (see 12) |
| Your licence key and a **computer ID** (see 6) | to check the licence |

You can read, copy or delete any of it. Message saving is **on** by default while the bot is online; you can switch it off on the **Database** page. That page also deletes old messages, or all saved messages of one server. Deleting the folder removes everything (this also removes your settings and your bot token). Data is kept until you delete it; only the message archive drops its oldest entries by itself, when it is full. The **Settings** page has an "Open data folder" button.

## 3. Where Vanguard connects to

The outside companies Vanguard contacts are these two (and Google, if you choose to sign in with it, see section 12):

* **Discord** (Discord Inc.: its API, gateway and image servers). This is how the bot works: reading the events your bot is allowed to see, and doing what you tell it. What Discord does with that is covered by [Discord's privacy policy](https://discord.com/privacy).
  * **Music:** when the bot is in a voice channel, it sends the music to Discord's voice servers, end-to-end encrypted. It does not listen: what people say is never decoded, saved or recorded.
* **GitHub** (GitHub, Inc., owned by Microsoft: its website, API and download servers), to
  * check for a new version and download it (the download is checked against a digital signature before it is installed; you can switch the automatic check off in Settings),
  * read the News page and the list of revoked licences, both signed by the owner.

  These are ordinary web requests, so GitHub (like any website) can see your IP address and that a request was made. Vanguard does not send your bot token, your computer ID, your messages or any server data to GitHub. [GitHub's privacy statement](https://docs.github.com/site-policy/privacy-policies/github-general-privacy-statement) covers what it does with those requests.

If you add an **internet radio station**, Vanguard connects to the address you typed in while it plays. The station can see your IP address, like when you open it in a browser. Members of your server can only pick from stations and songs you added; they can't make your PC open other addresses.

On your own PC there is also **a small listener** (`localhost`, port 8765 by default) for the "verify" link. It only runs while you switch the verify feature on, and only your computer can reach it unless you make it public yourself. A second one (`127.0.0.1`, port 47821) runs only while you are signing in, for five minutes at most.

If you use a Rich Presence feature, Vanguard also talks to the Discord app installed on the same PC.

There is **no telemetry**, no analytics, no advertising and no tracking in Vanguard, and it does not contact any server operated by its authors.

## 4. Artificial intelligence

Vanguard has **no AI in it**. Auto Moderation works with fixed rules (word lists, link lists, counters) that you set. No message, name or file is sent to an AI service, and none is used to train AI.

AI tools were used to help write parts of the source code and these documents. They have no connection to the program you run or to your data.

## 5. Uploads and files

Vanguard has no upload service, no cloud storage and no public storage bucket.

* If you send a file or picture through the bot, it goes to **Discord** and is stored by Discord. Delete the Discord message to remove it there.
* For attachments that members post, Vanguard saves the **link**, not the file.
* Full ticket transcripts and saved server copies are files on **your** PC.
* Deleting a message in Discord does **not** delete the copy in your local message archive. Delete that on the Database page.

## 6. The computer ID

For licensing, Vanguard creates an anonymous ID such as `VM-3F9A2C71B0D4`. It is a one-way hash of a few identifiers of your PC (on Windows: the machine GUID, the C: drive serial number and the computer name). It cannot be turned back into those values. The ID **stays on your PC** and is compared there with the signed list of revoked licences; it is not uploaded. You only share it if you choose to, for example to ask for support (**Settings → Copy ID**), or to get a key that is made for your PC. Such a key contains a shortened hash of the ID.

So that a key ends on the right day, Vanguard also remembers when a key was first used and the last time of day a GitHub answer showed. Both stay on your PC (`license.json`).

## 7. If you buy a key

Premium keys are sold for money. You pay the seller directly, not inside the program. When you buy a key from us, we receive:

| What | Why | Legal basis (GDPR) |
| --- | --- | --- |
| Your Discord name and ID, or your email address, and our messages about the purchase | to deliver the key, help you and handle refunds | needed for the contract, Art. 6(1)(b) |
| What you bought, when, the price and the key ID | to deliver the key and keep the records the law asks for | contract, Art. 6(1)(b), and legal duty, Art. 6(1)(c) |
| Your computer ID, if the key is made for one computer | to make a key that works on your PC only | contract, Art. 6(1)(b) |
| For crypto: the transaction and the wallet address | to check the payment and make refunds | contract, Art. 6(1)(b) |
| For gift cards or Discord gifts: the code | to receive the payment | contract, Art. 6(1)(b) |
| If a key or computer is revoked: its key ID or anonymous computer ID and the reason | to stop abuse | our legitimate interest in preventing abuse, Art. 6(1)(f) |

* **Who else sees it:** Discord, if we talk or you pay there; the middleman, if one is used for the trade (your Discord name, the payment or gift card code, and the key; you are told who it is before you pay); the company that issued the gift card, when it is redeemed; and tax authorities or advisers when the law requires it. **Crypto transactions are public on the blockchain for good**, and nobody can delete them. The list of revoked IDs is published on GitHub, without names.
* **Outside the EU:** Discord and GitHub are US companies, so data they handle can be processed in the United States. Their privacy policies explain the safeguards they use.
* **How long:** sales records as long as tax law requires. Everything else is deleted when it is no longer needed for the key, a refund or a dispute.
* You need to give us this data to buy a key. Without it we can't deliver one. There are no automated decisions about you, and we never sell the data.

## 8. Messages and members you handle as a moderator

When your bot is online it receives data that Discord sends to it: messages, members, roles, voice states and so on, depending on the intents you enable. Vanguard uses them to run the features you switched on (Auto Moderation, event log, tickets, ...). Please think about what the people in your server expect:

* Tell your members that moderation and logging exist (a rules channel is the usual place). There is a text you can copy in [SERVER_NOTICE.md](SERVER_NOTICE.md).
* Delete personal data when someone asks. Archived messages can be deleted on the Database page; cases, notes and transcripts are files in the data folder.
* If someone may be in danger, act yourself: see "If someone is in danger" in the [Terms](TERMS.md), section 7.
* Do not use the data for anything except running your server.

Discord's Developer Policy also applies to every bot. You are the developer of your own bot application.

## 9. Children

Vanguard is a tool for server owners and moderators. Discord's minimum age applies to everyone who uses it. It is not directed at children.

## 10. Security

Secrets are encrypted with Windows DPAPI, updates must carry the owner's signature, and files you did not create are never executed. No software is perfect. Keep your Windows account protected, never share the data folder, and if a token leaks, **reset it in the Discord Developer Portal at once**. Report security problems privately (see [SECURITY.md](SECURITY.md)).

## 11. Your rights

The data the program saves is on your PC, so you can see, change and delete it yourself. We have no copy of it.

For the data we hold about a **purchase**, you can ask us for a copy, to correct it, delete it, limit its use or move it to someone else, and you can object to its use. Write to us in the same place where you bought the key; we answer within one month, for free. Some sales records can't be deleted before the time tax law sets. You can also complain to the data protection authority of your country ([list for the EU](https://www.edpb.europa.eu/about-edpb/about-edpb/members_en)).

If you are a **member of a Discord server** that uses Vanguard, ask the people who run that server. They hold the data, not we.

## 12. Signing in with Discord or Google

When Vanguard starts, it asks if you want to connect your Discord or Google account. **You can say no**, and everything in Vanguard works the same. It is there so your name and picture show at the top of the window. Google sign-in is not switched on yet; what is written about it here applies once it is.

| | Discord | Google |
| --- | --- | --- |
| What Vanguard asks for | `identify` | `openid profile` |
| What it reads | account ID, username, display name, profile picture | account ID, name, profile picture |
| What it does **not** get | password, email, messages, friends, server list | password, email, contacts, Drive, Gmail, anything else |

* **How it works:** your normal browser opens Discord's or Google's own page. You log in there, so Vanguard never sees your password. The page then sends a one-time code back to Vanguard on your PC.
* **What is kept:** your name, account ID and picture, in the data folder on **your PC**. The access token is used once to read them and is then handed back (revoked). It is never saved.
* **Who gets it:** nobody. It is not sent to us or to anyone else, not sold, not used for advertising, not used to train AI, and not used to check your licence.
* **Why we may do this:** you choose it yourself (consent, GDPR Art. 6(1)(a)). You can take it back at any time.
* **How to undo it:** click your name at the top right and press **Sign out**. That deletes the name and picture from your PC. You can also remove Vanguard in Discord (User Settings, Authorized Apps) or in your [Google account](https://myaccount.google.com/connections).
* Discord and Google know that you signed in to Vanguard, and see your IP address. Their own policies apply: [Discord](https://discord.com/privacy), [Google](https://policies.google.com/privacy).

Vanguard's use of information received from Google APIs follows the [Google API Services User Data Policy](https://developers.google.com/terms/api-services-user-data-policy), including the Limited Use requirements.

## 13. Changes

If this policy changes, the new version is published in this repository with a new date, and the changes are visible in its history. If a change means that Vanguard would send data to anyone new, the release notes will say so.
