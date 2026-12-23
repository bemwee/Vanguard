// audio.h - where the sound comes from: music files (read by Windows, see win_audio.cpp) and internet radio.
// Whatever it was, it comes out as 48 kHz stereo, which is what Discord wants.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "net.h"

namespace vg {

class AudioSource {
public:
    virtual ~AudioSource() {}

    /// fills `out` with up to `frames` samples (left + right); 0 = over. May wait.
    virtual size_t read(int16_t* out, size_t frames) = 0;

    // seconds; 0 = nobody knows
    virtual double length() const { return 0; }

    // what a radio station says it is playing
    virtual std::string title() { return ""; }

    // from another thread: a waiting read() gives up
    virtual void cancel() {}
};

/// opens a music file; null + err when it can't be played
using AudioOpener = std::function<std::unique_ptr<AudioSource>(const std::string& path, std::string& err)>;

/// turns any sample rate and channel count into 48 kHz stereo
class Resampler {
public:
    Resampler(int rate, int channels);
    void push(const int16_t* samples, size_t frames);
    // nothing more is coming: let the last few samples out
    void finish();
    size_t pull(int16_t* out, size_t frames);
    // how many frames pull() could give right now
    size_t ready() const;

private:
    int rate_, channels_;
    // the filter: one row per position between two samples
    int taps_ = 0;
    std::vector<float> filter_;
    // left + right; the first `taps_` frames are history
    std::vector<float> in_;
    // position of the next output sample, in 1/48000 of an input sample
    long long pos_ = 0;
};

/// an MP3 station; understands .m3u and .pls links too
std::unique_ptr<AudioSource> openRadio(Net& net, const std::string& url, std::string& err);

}  // namespace vg
