#pragma once
#include "lighting.h"

namespace panda::wire {
// SPI2 runs at 80 MHz / 25. Four clocks per bit give 800 kbit/s.
// WS2812B needs a longer high pulse for a one than SK6812 RGBW.
// A zero is 1000 for both. The trailing 128 zero bytes latch the frame.
constexpr unsigned clockHz = 3200000;
constexpr size_t latchBytes = 128;
constexpr size_t capacity = maxPixels * 16 + latchBytes;
using Buffer = std::array<uint8_t, capacity>;

inline size_t encode(Buffer &out, const Pixels *pixels, size_t count, bool grb, bool rgbw) {
    size_t pos = 0;
    const uint8_t one = rgbw ? 0xc : 0xe;
    auto component = [&](uint8_t v) {
        for (int bit = 7; bit > 0; bit -= 2) {
            uint8_t high = (v & (1u << bit)) ? one : 8;
            uint8_t low = (v & (1u << (bit - 1))) ? one : 8;
            out[pos++] = uint8_t((high << 4) | low);
        }
    };
    for (size_t i = 0; i < std::min(count, maxPixels); ++i) {
        const auto c = pixels ? (*pixels)[i] : Color{};
        component(grb ? c.g : c.r);
        component(grb ? c.r : c.g);
        component(c.b);
        if (rgbw) component(c.w);
    }
    std::fill_n(out.begin() + pos, latchBytes, uint8_t{0});
    return pos + latchBytes;
}
} // namespace panda::wire
