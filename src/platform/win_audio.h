// win_audio.h - music files, read by Windows itself (Media Foundation): mp3, wav, flac, m4a, aac, wma ...
#pragma once
#include "../core/audio.h"

namespace vg {
namespace winplat {

std::unique_ptr<AudioSource> openMusicFile(const std::string& path, std::string& err);

}  // namespace winplat
}  // namespace vg
