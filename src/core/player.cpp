#include "player.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <opus.h>
#include "bot.h"

namespace vg {

using std::chrono::milliseconds;
using std::chrono::seconds;

// Decoder
static const size_t kSecond = (size_t)kSampleRate * 2;

Decoder::Decoder(Opener open, bool live) : live_(live) {
    th_ = std::thread([this, open] { run(open); });
}

Decoder::~Decoder() {
    cancel();
    if (th_.joinable())
        th_.join();
}

void Decoder::cancel() {
    std::lock_guard<std::mutex> l(mu_);
    quit_ = true;
    if (source_)
        source_->cancel();
    cv_.notify_all();
}

void Decoder::run(Opener open) {
    std::string err;
    std::unique_ptr<AudioSource> src;
    try {
        src = open(err);
    } catch (const std::exception& ex) {
        err = ex.what();
    }
    AudioSource* s = src.get();
    {
        std::lock_guard<std::mutex> l(mu_);
        source_ = std::move(src);
        if (s)
            length_ = s->length();
        else
            error_ = err.empty() ? "It can't be played." : err;
    }
    std::vector<int16_t> chunk((size_t)kFrame * 2 * 5);
    size_t total = 0;
    while (s && !quit_) {
        size_t n = s->read(chunk.data(), chunk.size() / 2);
        if (!n)
            break;
        total += n;
        std::unique_lock<std::mutex> l(mu_);
        if (!live_)
            cv_.wait(l, [this] { return quit_ || pcm_.size() < kSecond * 5; });
        pcm_.insert(pcm_.end(), chunk.begin(), chunk.begin() + (long)(n * 2));
        if (live_ && pcm_.size() > kSecond * 8)
            pcm_.erase(pcm_.begin(), pcm_.begin() + (long)(pcm_.size() - kSecond * 3));
    }
    {
        std::lock_guard<std::mutex> l(mu_);
        if (s && !total && !quit_)
            error_ = "There is no sound in it.";
        over_ = true;
        if (source_)
            title_ = source_->title();
        // closed here, on the thread that opened it
        src = std::move(source_);
    }
    src.reset();
    finished_ = true;
}

bool Decoder::take(std::vector<int16_t>& frame) {
    std::lock_guard<std::mutex> l(mu_);
    const size_t want = (size_t)kFrame * 2;
    if (pcm_.empty() || (pcm_.size() < want && !over_))
        return false;
    size_t n = std::min(want, pcm_.size());
    frame.assign(pcm_.begin(), pcm_.begin() + (long)n);
    frame.resize(want, 0);
    pcm_.erase(pcm_.begin(), pcm_.begin() + (long)n);
    cv_.notify_all();
    return true;
}

double Decoder::buffered() const {
    std::lock_guard<std::mutex> l(mu_);
    return (double)pcm_.size() / kSecond;
}

bool Decoder::over() const {
    std::lock_guard<std::mutex> l(mu_);
    return over_;
}

std::string Decoder::error() const {
    std::lock_guard<std::mutex> l(mu_);
    return error_;
}

double Decoder::length() const {
    std::lock_guard<std::mutex> l(mu_);
    return length_;
}

std::string Decoder::title() const {
    std::lock_guard<std::mutex> l(mu_);
    return source_ ? source_->title() : title_;
}

// Player: what people ask for
Player::Player(Engine& e, const std::string& gid) : e_(e), gid_(gid) {
    Json s = e_.store.getGs(gid, "music.state");
    volume_ = gain_ = (int)mod::clampNum(s["volume"], 60, 0, 200);
    loop_ = s["loop"].asStr() == "song" ? Song : s["loop"].asStr() == "queue" ? Queue : Off;
    quietSince_ = nextLook_ = Clock::now();
    th_ = std::thread([this] { run(); });
}

Player::~Player() {
    {
        std::lock_guard<std::mutex> l(mu_);
        quit_ = true;
    }
    wake_.notify_all();
    if (th_.joinable())
        th_.join();
}

std::string Player::channel() const {
    std::lock_guard<std::mutex> l(mu_);
    return want_;
}

void Player::join(const std::string& cid) {
    long long rate = e_.cache.channel(gid_, cid)["bitrate"].asInt();
    std::lock_guard<std::mutex> l(mu_);
    if (want_ != cid)
        note_.clear();
    want_ = cid;
    bitrate_ = (int)std::max(64000LL, std::min(128000LL, rate));
    wake_.notify_all();
}

size_t Player::add(const std::vector<Track>& tracks, bool next) {
    std::lock_guard<std::mutex> l(mu_);
    size_t at = next ? 0 : queue_.size();
    bool idle = !now_ && queue_.empty();
    size_t room = queue_.size() < 1000 ? 1000 - queue_.size() : 0;
    if (!room)
        throw UserError("The queue is full (1000 songs).");
    queue_.insert(queue_.begin() + (long)at, tracks.begin(),
                  tracks.begin() + (long)std::min(room, tracks.size()));
    note_.clear();
    wake_.notify_all();
    return idle ? 0 : at + 1;
}

void Player::leave() {
    std::lock_guard<std::mutex> l(mu_);
    queue_.clear();
    skip_ = now_ ? Everything : None;
    paused_ = false;
    want_.clear();
    note_.clear();
    wake_.notify_all();
}

void Player::skip() {
    std::lock_guard<std::mutex> l(mu_);
    skip_ = now_ ? Next : None;
    paused_ = false;
    wake_.notify_all();
}

void Player::stop() {
    std::lock_guard<std::mutex> l(mu_);
    queue_.clear();
    skip_ = now_ ? Everything : None;
    paused_ = false;
    note_.clear();
    wake_.notify_all();
}

void Player::pause(bool on) {
    std::lock_guard<std::mutex> l(mu_);
    paused_ = on;
    if (!on && want_.empty() && !queue_.empty()) {
        want_ = last_;
        note_.clear();
    }
    wake_.notify_all();
}

bool Player::paused() const {
    std::lock_guard<std::mutex> l(mu_);
    return paused_;
}

bool Player::playing() const {
    std::lock_guard<std::mutex> l(mu_);
    return now_ || !queue_.empty();
}

static const char* loopName(Player::Loop l) {
    return l == Player::Song ? "song" : l == Player::Queue ? "queue" : "off";
}

void Player::setVolume(int percent) {
    std::string loop;
    {
        std::lock_guard<std::mutex> l(mu_);
        volume_ = std::max(0, std::min(200, percent));
        percent = volume_;
        loop = loopName(loop_);
    }
    e_.store.setGs(gid_, "music.state", jobj({{"volume", percent}, {"loop", loop}}));
}

void Player::setLoop(Loop n) {
    int volume;
    {
        std::lock_guard<std::mutex> l(mu_);
        loop_ = n;
        volume = volume_;
    }
    e_.store.setGs(gid_, "music.state", jobj({{"volume", volume}, {"loop", loopName(n)}}));
}

void Player::shuffle() {
    std::lock_guard<std::mutex> l(mu_);
    std::shuffle(queue_.begin(), queue_.end(), std::mt19937(std::random_device{}()));
}

void Player::clear() {
    std::lock_guard<std::mutex> l(mu_);
    queue_.clear();
}

bool Player::remove(size_t i) {
    std::lock_guard<std::mutex> l(mu_);
    if (i >= queue_.size())
        return false;
    queue_.erase(queue_.begin() + (long)i);
    return true;
}

bool Player::first(size_t i) {
    std::lock_guard<std::mutex> l(mu_);
    if (i >= queue_.size())
        return false;
    std::rotate(queue_.begin(), queue_.begin() + (long)i, queue_.begin() + (long)i + 1);
    return true;
}

Json Player::state() const {
    std::lock_guard<std::mutex> l(mu_);
    Json rows = Json::array();
    for (size_t i = 0; i < queue_.size() && i < 200; i++)
        rows.push(jobj({{"title", queue_[i].title}, {"by", queue_[i].by}, {"radio", queue_[i].radio}}));
    Json now;
    if (now_)
        now = jobj({{"title", now_->title},
                    {"by", now_->by},
                    {"radio", now_->radio},
                    {"song", decoder_ ? decoder_->title() : ""},
                    {"at", played_ * 0.02},
                    {"length", decoder_ ? decoder_->length() : 0.0}});
    return jobj({{"channel", want_},
                 {"connected", connected_},
                 {"now", now},
                 {"queue", rows},
                 {"waiting", queue_.size()},
                 {"paused", paused_},
                 {"alone", alone_},
                 {"volume", volume_},
                 {"loop", loopName(loop_)},
                 {"note", note_}});
}

void Player::onVoiceState(const std::string& cid, const std::string& session) {
    std::lock_guard<std::mutex> l(mu_);
    have_ = cid;
    if (cid.empty()) {
        // our own goodbye, or somebody pressed Disconnect
        if (leaving_ > 0)
            leaving_--;
        else if (!want_.empty())
            thrownOut_ = true;
        session_.clear();
    } else {
        session_ = session;
        // a moderator dragged the bot into another channel
        if (!want_.empty() && asked_ == want_ && cid != want_) {
            want_ = asked_ = cid;
            newServer_ = true;
        }
    }
    wake_.notify_all();
}

void Player::onVoiceServer(const std::string& token, const std::string& endpoint) {
    std::lock_guard<std::mutex> l(mu_);
    token_ = token;
    // empty = the voice server went away, a new one follows
    endpoint_ = endpoint;
    newServer_ = true;
    wake_.notify_all();
}

// The player's thread
void Player::run() {
    while (!quit_) {
        bool sent = false;
        try {
            stepVoice();
            stepTrack();
            stepListeners();
            sent = stepSound();
        } catch (const std::exception& ex) {
            e_.log("error", std::string("The music player stumbled: ") + ex.what());
        }
        if (sent) {
            std::this_thread::sleep_until(nextFrame_);
            continue;
        }
        std::unique_lock<std::mutex> l(mu_);
        if (!quit_)
            wake_.wait_for(l, milliseconds(now_ && connected_ && !paused_ && !alone_ ? 10 : 100));
    }
    if (link_)
        link_->silence();
    link_.reset();
    if (!asked_.empty())
        e_.joinVoice(gid_, "");
    if (decoder_)
        decoder_->cancel();
    for (auto& d : old_)
        d->cancel();
    decoder_.reset();
    old_.clear();
    if (opus_)
        opus_encoder_destroy(opus_);
}

void Player::drop(const std::string& why) {
    link_.reset();
    gone_ = false;
    tries_ = 0;
    bool tell;
    {
        std::lock_guard<std::mutex> l(mu_);
        tell = !have_.empty();
        last_ = want_;
        want_.clear();
        asked_.clear();
        session_.clear();
        connected_ = false;
        note_ = why;
        if (now_)
            queue_.push_front(*now_);
        if (tell)
            leaving_++;
    }
    if (tell)
        e_.joinVoice(gid_, "");
    endTrack(false);
    e_.log("warn", "Music: " + why);
}

/// gets the bot into the channel it should be in, and keeps it there
void Player::stepVoice() {
    const Clock::time_point now = Clock::now();
    VoiceConnection::Options o;
    std::string want, asked, have;
    bool thrownOut, fresh;
    {
        std::lock_guard<std::mutex> l(mu_);
        want = want_;
        asked = asked_;
        have = have_;
        thrownOut = thrownOut_;
        fresh = newServer_;
        thrownOut_ = newServer_ = false;
        o.sessionId = session_;
        o.token = token_;
        o.endpoint = endpoint_;
    }
    if (thrownOut && !want.empty()) {
        drop("Somebody disconnected the bot from the voice channel.");
        return;
    }
    if (want.empty()) {
        if (link_)
            link_->silence();
        link_.reset();
        if (!asked.empty()) {
            {
                std::lock_guard<std::mutex> l(mu_);
                asked_.clear();
                connected_ = false;
                leaving_++;
            }
            e_.joinVoice(gid_, "");
        }
        return;
    }
    auto askAgain = [&](bool leaveFirst) {
        link_.reset();
        gone_ = false;
        {
            std::lock_guard<std::mutex> l(mu_);
            asked_ = want;
            session_.clear();
            token_.clear();
            endpoint_.clear();
            connected_ = false;
            if (leaveFirst)
                leaving_++;
        }
        askedAt_ = now;
        // a second question about the same channel is only answered after leaving it
        if (leaveFirst)
            e_.joinVoice(gid_, "");
        if (!e_.joinVoice(gid_, want))
            askedAt_ = now - seconds(6);
    };
    if (asked != want) {
        tries_ = 0;
        askAgain(have == want);
        return;
    }
    if (fresh) {
        // another voice server, or another channel: the old connection is of no use
        link_.reset();
        gone_ = false;
        askedAt_ = now;
    }
    if (link_) {
        VoiceConnection::State s = link_->state();
        {
            std::lock_guard<std::mutex> l(mu_);
            connected_ = s == VoiceConnection::Ready;
            if (connected_)
                leaving_ = 0;
        }
        if (s == VoiceConnection::Ready) {
            goneWhy_.clear();
            if (now - askedAt_ > seconds(30))
                tries_ = 0;
        }
        if (s != VoiceConnection::Lost && s != VoiceConnection::Gone)
            return;
        goneWhy_ = link_->why();
        gone_ = s == VoiceConnection::Gone;
        link_.reset();
        askedAt_ = now;
        std::lock_guard<std::mutex> l(mu_);
        connected_ = false;
        token_.clear();
        return;
    }
    if (!o.sessionId.empty() && !o.token.empty() && !o.endpoint.empty()) {
        o.net = e_.net;
        o.guildId = gid_;
        o.channelId = want;
        o.userId = e_.cache.me()["id"].text();
        Engine* e = &e_;
        o.log = [e](const std::string& t) {
            e->log("info", "Music: " + t);
        };
        link_.reset(new VoiceConnection(o));
        askedAt_ = now;
        return;
    }
    // Discord hasn't answered, or the connection was lost. A move takes a moment, so wait before trying
    // again.
    if (now - askedAt_ < seconds(goneWhy_.empty() ? 8 : 3))
        return;
    if (++tries_ > 4 || (gone_ && tries_ > 1)) {
        std::string why = goneWhy_;
        goneWhy_.clear();
        drop(why.empty() ? "Discord didn't let the bot into the voice channel." : why);
        return;
    }
    askAgain(!have.empty());
}

void Player::startTrack() {
    std::lock_guard<std::mutex> l(mu_);
    // somebody may have emptied it just now
    if (queue_.empty())
        return;
    now_.reset(new Track(queue_.front()));
    queue_.pop_front();
    played_ = 0;
    started_ = false;
    Track t = *now_;
    Engine* e = &e_;
    decoder_ = std::make_shared<Decoder>(
        [t, e](std::string& err) -> std::unique_ptr<AudioSource> {
            if (t.radio)
                return openRadio(*e->net, t.source, err);
            if (e->opt.openAudio)
                return e->opt.openAudio(t.source, err);
            err = "Music files can't be played on this computer.";
            return nullptr;
        },
        t.radio);
    if (opus_)
        opus_encoder_ctl(opus_, OPUS_RESET_STATE);
}

void Player::endTrack(bool keep) {
    std::lock_guard<std::mutex> l(mu_);
    if (decoder_) {
        // a radio station can take a while to hang up: it does that on its own
        decoder_->cancel();
        old_.push_back(decoder_);
    }
    decoder_.reset();
    if (now_ && keep && loop_ == Song)
        queue_.push_front(*now_);
    else if (now_ && keep && loop_ == Queue)
        queue_.push_back(*now_);
    now_.reset();
    skip_ = None;
}

void Player::stepTrack() {
    old_.erase(std::remove_if(old_.begin(), old_.end(),
                              [](const std::shared_ptr<Decoder>& d) { return d->finished(); }),
               old_.end());
    std::shared_ptr<Decoder> d;
    bool radio, next, skip, keep;
    std::string title;
    {
        std::lock_guard<std::mutex> l(mu_);
        d = decoder_;
        skip = skip_ != None;
        radio = now_ && now_->radio;
        title = now_ ? now_->title : "";
        next = !now_ && !queue_.empty() && !want_.empty();
        // a skipped song doesn't come straight back, but it stays part of a queue that goes round
        keep = skip_ == Next && loop_ == Queue;
    }
    if (next) {
        radioTries_ = 0;
        startTrack();
        return;
    }
    if (!d)
        return;
    if (skip) {
        endTrack(keep);
        return;
    }
    if (!d->over() || d->buffered() > 0)
        return;
    std::string err = d->error();
    if (radio) {
        // stations hang up now and then
        bool played;
        {
            std::lock_guard<std::mutex> l(mu_);
            played = played_ > 50 * 30;
        }
        if (played)
            radioTries_ = 0;
        if (err.empty() && ++radioTries_ <= 5) {
            int tries = radioTries_;
            e_.log("info", "Music: \"" + title + "\" hung up, connecting again.");
            {
                std::lock_guard<std::mutex> l(mu_);
                queue_.push_front(*now_);
                decoder_->cancel();
                old_.push_back(decoder_);
                decoder_.reset();
                now_.reset();
            }
            startTrack();
            radioTries_ = tries;
            return;
        }
        if (err.empty())
            err = "The station keeps hanging up.";
    }
    if (!err.empty()) {
        e_.log("warn", "Music: \"" + title + "\" was left out. " + err);
        std::lock_guard<std::mutex> l(mu_);
        note_ = "\"" + title + "\" was left out: " + err;
    }
    endTrack(err.empty());
}

void Player::stepListeners() {
    Clock::time_point now = Clock::now();
    if (now < nextLook_)
        return;
    nextLook_ = now + seconds(1);
    std::string cid;
    bool idle;
    {
        std::lock_guard<std::mutex> l(mu_);
        cid = want_;
        idle = !now_ && queue_.empty();
    }
    if (cid.empty()) {
        quietSince_ = now;
        return;
    }
    bool alone = true;
    for (const std::string& uid : e_.cache.inVoice(gid_, cid))
        if (!e_.cache.member(gid_, uid)["user"]["bot"].asBool() && uid != e_.cache.me()["id"].text())
            alone = false;
    {
        std::lock_guard<std::mutex> l(mu_);
        alone_ = alone;
    }
    if (!alone && !idle)
        quietSince_ = now;
    long long minutes = e_.modules.cfg(gid_, "music")["leave"].asInt();
    if (minutes > 0 && now - quietSince_ >= std::chrono::minutes(minutes)) {
        leave();
        std::lock_guard<std::mutex> l(mu_);
        note_ = alone ? "Left the channel, nobody was listening." : "Left the channel, the queue was empty.";
    }
}

bool Player::stepSound() {
    std::shared_ptr<Decoder> d;
    int volume = 0;
    bool radio = false;
    {
        std::lock_guard<std::mutex> l(mu_);
        if (!paused_ && !alone_ && skip_ == None && connected_ && now_) {
            d = decoder_;
            volume = volume_;
            radio = now_->radio;
        }
    }
    std::vector<int16_t> frame;
    bool sound = false;
    if (d && link_) {
        // a little in hand before the first note, more for radio
        if (!started_ && (d->over() || d->buffered() >= (radio ? 1.5 : 0.3)))
            started_ = true;
        sound = started_ && d->take(frame);
        // ran dry: collect some again instead of stuttering
        if (!sound)
            started_ = false;
    }
    if (!sound) {
        if (sending_ && link_)
            link_->silence();
        sending_ = false;
        exact_.reset();
        return false;
    }
    if (!exact_)
        exact_.reset(new ExactSleep);
    Clock::time_point now = Clock::now();
    if (!sending_ || now - nextFrame_ > milliseconds(200))
        nextFrame_ = now;
    nextFrame_ += milliseconds(20);
    sending_ = true;
    link_->send(encode(frame, volume));
    std::lock_guard<std::mutex> l(mu_);
    played_++;
    return true;
}

std::string Player::encode(std::vector<int16_t>& pcm, int volume) {
    int rate;
    {
        std::lock_guard<std::mutex> l(mu_);
        rate = bitrate_;
    }
    if (!opus_) {
        int err = 0;
        opus_ = opus_encoder_create(kSampleRate, 2, OPUS_APPLICATION_AUDIO, &err);
        if (!opus_)
            throw std::runtime_error("the sound encoder didn't start");
    }
    if (rate != encoderRate_) {
        opus_encoder_ctl(opus_, OPUS_SET_BITRATE(rate));
        encoderRate_ = rate;
    }
    // 50% should sound half as loud, so the curve is not a straight line. Gliding there avoids a crackle.
    auto curve = [](int percent) {
        return percent <= 100 ? std::pow(percent / 100.f, 1.6f) : percent / 100.f;
    };
    float from = curve(gain_), to = curve(volume);
    gain_ = volume;
    for (int i = 0; i < kFrame; i++) {
        float g = from + (to - from) * i / kFrame;
        for (int c = 0; c < 2; c++) {
            float v = pcm[(size_t)(i * 2 + c)] * g;
            pcm[(size_t)(i * 2 + c)] = (int16_t)std::lrint(std::max(-32768.f, std::min(32767.f, v)));
        }
    }
    unsigned char out[1276];
    int n = opus_encode(opus_, pcm.data(), kFrame, out, sizeof out);
    if (n < 0)
        throw std::runtime_error(opus_strerror(n));
    return std::string((const char*)out, (size_t)n);
}

}  // namespace vg
