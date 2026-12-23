#ifdef _WIN32
#include "win_audio.h"
#include <vector>
#include "../core/util.h"
#include "winstr.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <wrl/client.h>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "ole32.lib")

namespace vg {
namespace {

using Microsoft::WRL::ComPtr;

const DWORD kAudio = (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM;

/// COM and Media Foundation, for as long as a file is open
struct MediaFoundation {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HRESULT mf = MFStartup(MF_VERSION, MFSTARTUP_LITE);

    ~MediaFoundation() {
        if (SUCCEEDED(mf))
            MFShutdown();
        if (SUCCEEDED(com))
            CoUninitialize();
    }
};

// opened, read and closed on one thread (the one that decodes)
class MusicFile : public AudioSource {
public:
    bool open(const std::string& path, std::string& err) {
        if (FAILED(system_.mf)) {
            err = "Windows can't play music here. On Windows N, install the Media Feature Pack.";
            return false;
        }
        if (FAILED(MFCreateSourceReaderFromURL(winplat::toWide(path).c_str(), nullptr, &reader_))) {
            err = fileExists(path) ? "Windows can't play this kind of file." : "That file is gone.";
            return false;
        }
        ComPtr<IMFMediaType> want;
        reader_->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
        reader_->SetStreamSelection(kAudio, TRUE);
        if (FAILED(MFCreateMediaType(&want)) || FAILED(want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) ||
            FAILED(want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) ||
            FAILED(want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) ||
            FAILED(reader_->SetCurrentMediaType(kAudio, nullptr, want.Get())) || !readFormat()) {
            err = "There is no sound in this file that Windows can read.";
            return false;
        }
        PROPVARIANT v;
        PropVariantInit(&v);
        LONGLONG t = 0;
        if (SUCCEEDED(
                reader_->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v)) &&
            SUCCEEDED(PropVariantToInt64(v, &t)))
            length_ = (double)t / 1e7;
        PropVariantClear(&v);
        return true;
    }

    size_t read(int16_t* out, size_t frames) override {
        while (!sound_->ready() && !over_)
            decode();
        return sound_->pull(out, frames);
    }

    double length() const override { return length_; }

private:
    bool readFormat() {
        ComPtr<IMFMediaType> type;
        UINT32 rate = 0, channels = 0;
        if (FAILED(reader_->GetCurrentMediaType(kAudio, &type)) ||
            FAILED(type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)) ||
            FAILED(type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) || !rate || !channels)
            return false;
        channels_ = channels;
        sound_.reset(new Resampler((int)rate, (int)channels));
        return true;
    }

    void decode() {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        HRESULT hr = reader_->ReadSample(kAudio, 0, nullptr, &flags, nullptr, &sample);
        // some AAC files only show their real sample rate once decoding starts
        if (SUCCEEDED(hr) && (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && !readFormat())
            hr = E_FAIL;
        if (SUCCEEDED(hr) && sample) {
            ComPtr<IMFMediaBuffer> buffer;
            BYTE* data = nullptr;
            DWORD bytes = 0;
            if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer)) &&
                SUCCEEDED(buffer->Lock(&data, nullptr, &bytes))) {
                sound_->push((const int16_t*)data, bytes / (2 * channels_));
                buffer->Unlock();
            }
        }
        if (FAILED(hr) || (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR))) {
            over_ = true;
            sound_->finish();
        }
    }

    MediaFoundation system_;
    ComPtr<IMFSourceReader> reader_;
    std::unique_ptr<Resampler> sound_;
    size_t channels_ = 2;
    double length_ = 0;
    bool over_ = false;
};

}  // namespace

std::unique_ptr<AudioSource> winplat::openMusicFile(const std::string& path, std::string& err) {
    std::unique_ptr<MusicFile> f(new MusicFile());
    if (!f->open(path, err))
        return nullptr;
    return f;
}

}  // namespace vg
#endif  // _WIN32
