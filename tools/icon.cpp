// icon.cpp - writes assets/vanguard.ico from the logo in src/ui/logo.cpp (dev tool, not shipped).
// usage: icon <file.ico>
#include <cstdio>
#include <string>
#include "../src/ui/logo.h"
using namespace vg;

static void put(std::string& s, unsigned v, int bytes) {
    for (int i = 0; i < bytes; i++)
        s += (char)((v >> (8 * i)) & 255);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: icon <file.ico>\n");
        return 1;
    }
    const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 128, 256};
    const int n = (int)(sizeof sizes / sizeof sizes[0]);
    std::string head, body;
    put(head, 0, 2);
    put(head, 1, 2);
    put(head, n, 2);
    for (int s : sizes) {
        std::vector<unsigned char> px = LogoPixels(s, IM_COL32(255, 140, 200, 255),
                                                   IM_COL32(240, 84, 160, 255), IM_COL32(110, 32, 76, 255));
        // a bitmap: 40 bytes of header, the rows from the bottom up, then an empty transparency mask
        std::string bmp;
        put(bmp, 40, 4);
        put(bmp, s, 4);
        put(bmp, s * 2, 4);
        put(bmp, 1, 2);
        put(bmp, 32, 2);
        for (int i = 0; i < 6; i++)
            put(bmp, 0, 4);
        for (int y = s - 1; y >= 0; y--)
            for (int x = 0; x < s; x++) {
                const unsigned char* p = &px[((size_t)y * s + x) * 4];
                put(bmp, p[2] | p[1] << 8 | p[0] << 16 | (unsigned)p[3] << 24, 4);
            }
        bmp.append((size_t)((s + 31) / 32 * 4 * s), '\0');
        put(head, s & 255, 1);
        put(head, s & 255, 1);
        put(head, 0, 2);
        put(head, 1, 2);
        put(head, 32, 2);
        put(head, (unsigned)bmp.size(), 4);
        put(head, (unsigned)(6 + 16 * n + body.size()), 4);
        body += bmp;
    }
    FILE* f = std::fopen(argv[1], "wb");
    if (!f)
        return 1;
    std::fwrite(head.data(), 1, head.size(), f);
    std::fwrite(body.data(), 1, body.size(), f);
    std::fclose(f);
    return 0;
}
