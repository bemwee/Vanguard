#include "picture.h"
#include <map>

namespace vg {

std::function<ImTextureID(const unsigned char* pixels, int w, int h)> MakeTexture;

namespace {
struct Loaded {
    ImTextureID tex = 0;
    std::string key;
};

std::map<std::string, Loaded> pictures;
}  // namespace

void ForgetPictures() {
    pictures.clear();
}

ImTextureID Picture(App& a, const std::string& place, const std::string& key, int w, int h,
                    const std::function<std::string()>& load) {
    if (key.empty() || !MakeTexture || !a.C().platform().decodeImage)
        return 0;
    Loaded& p = pictures[place];
    if (p.key == key)
        return p.tex;
    p.key = key;
    p.tex = 0;
    std::string file = load(), pixels;
    if (!file.empty() && a.C().platform().decodeImage(file, w, h, pixels) &&
        pixels.size() == (size_t)w * h * 4)
        p.tex = MakeTexture((const unsigned char*)pixels.data(), w, h);
    return p.tex;
}

}  // namespace vg
