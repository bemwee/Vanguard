// music.h - the music player: one queue per server, playing your own files and internet radio into a voice
// channel. The files and stations are the same for every server and are chosen in the window; people in
// Discord can only pick from them, never send the bot to an address of their own.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "json.h"

namespace vg {

class Engine;
class Player;

struct Track {
    std::string title;
    // a file, or a station's address
    std::string source;
    bool radio = false;
    // who asked for it
    std::string by;
};

class Music {
public:
    explicit Music(Engine& e);
    ~Music();

    // What there is to play
    /// {folder, count, rows: [{id, title, radio}]}
    Json library(const std::string& search, size_t max = 200);
    void setFolder(const std::string& path);
    // look at the folder again
    void rescan();
    void addStation(const std::string& name, const std::string& url);
    void removeStation(const std::string& id);
    /// what somebody typed or picked: an id, or the best match for the words. Throws UserError.
    Track find(const std::string& what);
    /// [{name, value}] for the list Discord shows while typing
    Json suggestions(const std::string& typed);

    // Playing. All of these return a sentence for the person who asked, and throw UserError.
    std::string play(const std::string& gid, const std::string& channelId, const std::vector<Track>& tracks,
                     bool next = false);
    // the whole folder, mixed
    std::string playAll(const std::string& gid, const std::string& channelId, const std::string& by);
    /// pause, resume, toggle, skip, stop, shuffle, clear, leave, volume, loop, remove, first
    std::string control(const std::string& gid, const std::string& what, const Json& value = Json());
    Json state(const std::string& gid);
    /// the queue as a Discord message, with buttons
    Json card(const std::string& gid);

    // From Discord
    /// a member's slash command or button; checks the settings and the voice channel they are in
    std::string command(const std::string& gid, const Json& member, const std::string& what,
                        const Json& value);
    void onEvent(const std::string& type, const Json& d);
    // the bot goes offline
    void stopAll();

private:
    struct Entry {
        std::string id;
        Track track;
    };

    std::shared_ptr<Player> player(const std::string& gid);
    // null when nothing ever played there
    std::shared_ptr<Player> existing(const std::string& gid);
    // may the bot talk in this channel? Throws UserError when not.
    void checkChannel(const std::string& gid, const std::string& channelId);
    std::vector<Entry> entries();
    // ranked, best first
    std::vector<Entry> matches(const std::string& words);
    Json saved() const;
    Engine& e_;
    std::mutex mu_, libMu_;
    std::map<std::string, std::shared_ptr<Player>> players_;
    // the files, as they were found
    std::vector<Entry> files_;
    std::string scanned_;
};

}  // namespace vg
