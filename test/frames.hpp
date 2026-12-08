#pragma once
#include <cstdint>
#include <vector>

// RGB0 frame, rows 0..15 of the memory buffer are pure green (marks the first memory row, i.e. what vflip moves)
inline std::vector<uint8_t> frame(int w, int h, int n, int bpp = 4) { // bpp 4 = RGB0, 3 = RGB24
    std::vector<uint8_t> f(static_cast<size_t>(w) * h * bpp);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t* p = &f[(static_cast<size_t>(y) * w + x) * bpp];
            if (y < 16) { p[0] = 0; p[1] = 255; p[2] = 0; }
            else { p[0] = static_cast<uint8_t>(x + n * 3); p[1] = 40; p[2] = static_cast<uint8_t>(200 - y / 2); }
            if (bpp == 4) p[3] = 0;
        }
    return f;
}
