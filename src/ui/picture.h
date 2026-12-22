// picture.h - pictures from files and from Discord, ready to draw.
#pragma once
#include <functional>
#include <string>
#include "app.h"

namespace vg {

/// makes a picture the graphics card can draw (filled in by the Windows window). Without it, as in the
/// tests, there are no pictures and Picture() gives 0.
extern std::function<ImTextureID(const unsigned char* pixels, int w, int h)> MakeTexture;
// the graphics device was lost: load the pictures again
void ForgetPictures();

/// The picture for one place on the screen ("discord", "bot.banner"), cut to w x h. `key` says which picture
/// it is: `load` is only asked for the file when the key changed.
ImTextureID Picture(App& a, const std::string& place, const std::string& key, int w, int h,
                    const std::function<std::string()>& load);

}  // namespace vg
