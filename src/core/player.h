// player.h - what plays in one voice channel: gets the bot in there, decodes ahead of time, and sends 20 ms
// of sound every 20 ms. One thread per server that plays something, one more per song that is being decoded.
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "audio.h"
#include "music.h"
#include "util.h"
#include "voice.h"

struct OpusEncoder;

namespace vg {

/// reads a song on its own thread, a few seconds ahead
class Decoder {
public:
    using Opener = std::function<std::unique_ptr<AudioSource>(std::string& err)>;

    // live = radio: when nobody takes the sound, the oldest is dropped instead of waiting
    Decoder(Opener open, bool live);
    ~Decoder();

    /// one frame of 20 ms; false = not enough yet, or over
    bool take(std::vector<int16_t>& frame);
    double buffered() const;
    // everything has been read (there may still be sound in the buffer)
    bool over() const;
    std::string error() const;
    double length() const;
    std::string title() const;
    // stop reading; does not wait
    void cancel();

    bool finished() const { return finished_.load(); }

private:
    void run(Opener open);
    bool live_;
    std::atomic<bool> quit_{false}, finished_{false};
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::unique_ptr<AudioSource> source_;
    std::deque<int16_t> pcm_;
    std::string error_, title_;
    double length_ = 0;
    bool over_ = false;
    std::thread th_;
};

class Player {
public:
    enum Loop { Off, Song, Queue };

    Player(Engine& e, const std::string& gid);
    ~Player();

    // "" = not in voice, or on its way out
    std::string channel() const;
    void join(const std::string& channelId);
    // returns the place in the queue, 0 = plays right away
    size_t add(const std::vector<Track>& tracks, bool next);
    void leave();
    void skip();
    // the queue is forgotten too
    void stop();
    // resuming also goes back into the channel the bot was thrown out of
    void pause(bool on);
    bool paused() const;
    bool playing() const;
    void setVolume(int percent);
    void setLoop(Loop l);
    void shuffle();
    void clear();
    bool remove(size_t i);
    // play this one after the current song
    bool first(size_t i);
    Json state() const;

    // Discord's answers to joining
    void onVoiceState(const std::string& channelId, const std::string& sessionId);
    void onVoiceServer(const std::string& token, const std::string& endpoint);

private:
    using Clock = std::chrono::steady_clock;

    void run();
    void stepVoice();
    void stepTrack();
    // true = a packet went out
    bool stepSound();
    void stepListeners();
    // gives up on the channel; the queue stays, so that it can go on later
    void drop(const std::string& why);
    void startTrack();
    // the song is over; keep = it may go back into the queue
    void endTrack(bool keep);
    std::string encode(std::vector<int16_t>& frame, int volume);

    Engine& e_;
    std::string gid_;
    std::atomic<bool> quit_{false};
    mutable std::mutex mu_;
    std::condition_variable wake_;

    // Shared, under mu_
    std::deque<Track> queue_;
    std::unique_ptr<Track> now_;
    std::shared_ptr<Decoder> decoder_;
    // want: where to be. asked: what Discord was told. have: where Discord says the bot is.
    // last: where it was before it was thrown out.
    std::string want_, asked_, have_, last_, session_, token_, endpoint_;
    std::string note_;

    enum { None, Next, Everything } skip_ = None;

    bool paused_ = false, alone_ = false, connected_ = false, newServer_ = false, thrownOut_ = false;
    int volume_ = 60, bitrate_ = 64000;
    Loop loop_ = Off;
    // frames sent of this song
    long long played_ = 0;
    // expected "you left" messages while joining again
    int leaving_ = 0;

    // Only used by the player's thread
    std::unique_ptr<VoiceConnection> link_;
    std::vector<std::shared_ptr<Decoder>> old_;
    OpusEncoder* opus_ = nullptr;
    // only while there is sound to send
    std::unique_ptr<ExactSleep> exact_;
    Clock::time_point askedAt_, nextFrame_, nextLook_, quietSince_, goneAt_;
    int tries_ = 0, radioTries_ = 0;
    int gain_ = 60, encoderRate_ = 0;
    bool started_ = false, sending_ = false, gone_ = false;
    std::string goneWhy_;
    std::thread th_;
};

}  // namespace vg
