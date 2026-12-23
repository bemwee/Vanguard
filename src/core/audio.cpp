#include "audio.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include "util.h"
#include "voice.h"
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include <dr_mp3.h>

namespace vg {

// Resampler: a windowed sinc filter, looked up between 256 steps
static const int kSteps = 256;

Resampler::Resampler(int rate, int channels) : rate_(std::max(1000, rate)), channels_(std::max(1, channels)) {
    if (rate_ == kSampleRate)
        return;
    const double pi = 3.14159265358979323846;
    // going down, everything Discord couldn't carry has to be filtered out first
    double cut = std::min(1.0, (double)kSampleRate / rate_) * 0.95;
    int half = (int)std::ceil(16 / cut);
    taps_ = half * 2;
    filter_.resize((size_t)(kSteps + 1) * taps_);
    for (int s = 0; s <= kSteps; s++) {
        float* row = &filter_[(size_t)s * taps_];
        double sum = 0;
        for (int t = 0; t < taps_; t++) {
            double x = t - half + 1 - (double)s / kSteps, w = x / half;
            double sinc = std::fabs(x) < 1e-9 ? cut : std::sin(pi * cut * x) / (pi * x);
            double window =
                std::fabs(w) >= 1 ? 0 : 0.42 + 0.5 * std::cos(pi * w) + 0.08 * std::cos(2 * pi * w);
            row[t] = (float)(sinc * window);
            sum += row[t];
        }
        for (int t = 0; t < taps_; t++)
            row[t] = (float)(row[t] / sum);
    }
    // silence before the first sample
    in_.assign((size_t)(half - 1) * 2, 0.f);
}

void Resampler::push(const int16_t* s, size_t frames) {
    in_.reserve(in_.size() + frames * 2);
    for (size_t i = 0; i < frames; i++, s += channels_) {
        float l = s[0], r = channels_ > 1 ? s[1] : s[0];
        // 5.1: the voices are in the middle speaker
        if (channels_ >= 6) {
            l = 0.6f * l + 0.4f * s[2];
            r = 0.6f * r + 0.4f * s[2];
        }
        in_.push_back(l);
        in_.push_back(r);
    }
}

void Resampler::finish() {
    in_.insert(in_.end(), (size_t)taps_, 0.f);
}

size_t Resampler::ready() const {
    long long have = (long long)in_.size() / 2 - taps_ - pos_ / kSampleRate;
    if (rate_ == kSampleRate)
        return in_.size() / 2;
    return have <= 0 ? 0 : (size_t)(have * kSampleRate / rate_);
}

static int16_t toSample(float v) {
    return (int16_t)std::lrint(std::max(-32768.f, std::min(32767.f, v)));
}

size_t Resampler::pull(int16_t* out, size_t frames) {
    size_t n = std::min(frames, ready());
    if (rate_ == kSampleRate) {
        for (size_t i = 0; i < n * 2; i++)
            out[i] = toSample(in_[i]);
        in_.erase(in_.begin(), in_.begin() + (long)(n * 2));
        return n;
    }
    for (size_t i = 0; i < n; i++, pos_ += rate_) {
        const float* s = &in_[(size_t)(pos_ / kSampleRate) * 2];
        float where = (float)(pos_ % kSampleRate) * kSteps / kSampleRate;
        int step = (int)where;
        float mix = where - step, l = 0, r = 0;
        const float *a = &filter_[(size_t)step * taps_], *b = a + taps_;
        for (int t = 0; t < taps_; t++) {
            float k = a[t] + (b[t] - a[t]) * mix;
            l += s[t * 2] * k;
            r += s[t * 2 + 1] * k;
        }
        out[i * 2] = toSample(l);
        out[i * 2 + 1] = toSample(r);
    }
    // forget what is behind us
    size_t used = std::min((size_t)(pos_ / kSampleRate), in_.size() / 2);
    in_.erase(in_.begin(), in_.begin() + (long)(used * 2));
    pos_ -= (long long)used * kSampleRate;
    return n;
}

// Radio
namespace {

/// StreamTitle='Artist - Song';StreamUrl='';
std::string icyTitle(const std::string& meta) {
    const std::string key = "StreamTitle='";
    size_t a = meta.find(key);
    if (a == std::string::npos)
        return "";
    a += key.size();
    size_t b = meta.find("';", a);
    return clip(trim(cleanUtf8(meta.substr(a, b == std::string::npos ? b : b - a))), 200);
}

class Mp3Radio : public AudioSource {
public:
    explicit Mp3Radio(std::unique_ptr<HttpStream> s) : stream_(std::move(s)) {
        drmp3dec_init(&dec_);
        metaEvery_ = (size_t)std::max(0, std::atoi(stream_->head.header("icy-metaint").c_str()));
        untilMeta_ = metaEvery_;
    }

    size_t read(int16_t* out, size_t frames) override {
        while (!sound_ || !sound_->ready()) {
            // half a megabyte without a single note is something else than MP3
            if (!decode() && (silent_ > 512 * 1024 || !more()))
                return 0;
        }
        return sound_->pull(out, frames);
    }

    std::string title() override {
        std::lock_guard<std::mutex> l(mu_);
        return title_;
    }

    void cancel() override { stream_->cancel(); }

private:
    /// one MP3 frame; false = not enough data yet
    bool decode() {
        // the decoder looks ahead to be sure that it really found a frame
        if (mp3_.size() < 4096)
            return false;
        drmp3dec_frame_info info;
        int got = drmp3dec_decode_frame(&dec_, (const drmp3_uint8*)mp3_.data(),
                                        (int)std::min<size_t>(mp3_.size(), 16384), pcm_, &info);
        if (info.frame_bytes <= 0) {
            // nothing that looks like MP3 in here
            mp3_.erase(0, mp3_.size() - 2048);
            return false;
        }
        mp3_.erase(0, (size_t)info.frame_bytes);
        if (got <= 0)
            return true;
        silent_ = 0;
        int rate = (int)info.sample_rate, channels = (int)info.channels;
        if (!sound_ || rate != rate_ || channels != channels_) {
            sound_.reset(new Resampler(rate, channels));
            rate_ = rate;
            channels_ = channels;
        }
        sound_->push(pcm_, (size_t)got);
        return true;
    }

    /// more bytes from the station, without the song titles in between
    bool more() {
        char buf[8192];
        size_t want = metaEvery_ ? std::min(untilMeta_, sizeof buf) : sizeof buf;
        size_t n = stream_->read(buf, want);
        if (!n)
            return false;
        mp3_.append(buf, n);
        silent_ += n;
        if (!metaEvery_ || (untilMeta_ -= n) > 0)
            return true;
        untilMeta_ = metaEvery_;
        std::string len = exactly(1);
        if (len.empty())
            return false;
        size_t size = (unsigned char)len[0] * 16u;
        std::string meta = exactly(size), t = icyTitle(meta);
        if (!t.empty()) {
            std::lock_guard<std::mutex> l(mu_);
            title_ = t;
        }
        return meta.size() == size;
    }

    std::string exactly(size_t n) {
        std::string s(n, '\0');
        size_t have = 0;
        while (have < n) {
            size_t got = stream_->read(&s[have], n - have);
            if (!got)
                return "";
            have += got;
        }
        return s;
    }

    std::unique_ptr<HttpStream> stream_;
    drmp3dec dec_;
    int16_t pcm_[DRMP3_MAX_SAMPLES_PER_FRAME];
    std::string mp3_;
    size_t metaEvery_ = 0, untilMeta_ = 0;
    // bytes since the last bit of sound
    size_t silent_ = 0;
    std::unique_ptr<Resampler> sound_;
    int rate_ = 0, channels_ = 0;
    std::mutex mu_;
    std::string title_;
};

/// the first address in a .m3u or .pls file
std::string firstLink(HttpStream& s) {
    std::string text;
    char buf[4096];
    while (text.size() < 65536) {
        size_t n = s.read(buf, sizeof buf);
        if (!n)
            break;
        text.append(buf, n);
    }
    if (contains(text, "#EXT-X-"))
        return "";
    for (const std::string& line : split(text, '\n')) {
        size_t at = line.find("http");
        if (at != std::string::npos && (at == 0 || line[at - 1] == '='))
            return trim(line.substr(at));
    }
    return "";
}

}  // namespace

std::unique_ptr<AudioSource> openRadio(Net& net, const std::string& address, std::string& err) {
    std::string url = address;
    for (int hop = 0; hop < 3; hop++) {
        std::unique_ptr<HttpStream> s =
            net.openStream(url, {{"Icy-MetaData", "1"}, {"User-Agent", "Vanguard"}}, err);
        if (!s)
            return nullptr;
        if (s->head.status != 200) {
            err = "The station answered with error " + std::to_string(s->head.status) + ".";
            return nullptr;
        }
        std::string type = lower(s->head.header("content-type")), path = lower(url.substr(0, url.find('?')));
        if (contains(type, "mpegurl") || contains(type, "scpls") || endsWith(path, ".m3u") ||
            endsWith(path, ".m3u8") || endsWith(path, ".pls")) {
            url = firstLink(*s);
            if (url.empty()) {
                err = "That playlist has no station Vanguard can play. Look for the station's MP3 address.";
                return nullptr;
            }
            continue;
        }
        if (contains(type, "aac") || contains(type, "ogg") || contains(type, "text/")) {
            err = contains(type, "text/")
                      ? "That is a web page, not a station. Look for the station's MP3 address."
                      : "That station doesn't send MP3. Most stations have an MP3 address as well.";
            return nullptr;
        }
        return std::unique_ptr<AudioSource>(new Mp3Radio(std::move(s)));
    }
    err = "That address only leads to more playlists.";
    return nullptr;
}

}  // namespace vg
