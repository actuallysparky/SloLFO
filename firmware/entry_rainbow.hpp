#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
namespace slolfo {
constexpr uint64_t entry_rainbow_us=1'000'000;
inline bool entry_rainbow_visible(bool entered,uint64_t now,uint64_t begin) {
    return entered && now>=begin && now-begin<entry_rainbow_us;
}
inline float rainbow_wrap(float value) { return value-std::floor(value); }
inline uint8_t entry_rainbow_channel(float hue,float offset) {
    const float d=rainbow_wrap(hue-offset);
    return uint8_t(std::round(std::clamp(1.0f-std::min(d,1.0f-d)*3.0f,0.0f,1.0f)*28.0f));
}
template<class Color>
std::array<Color,64> entry_rainbow_frame(uint64_t now) {
    // Bearamin Matrix Core's liquid rainbow hue math (with SloFO LED levels).
    const uint64_t ms=now/1000;
    const float phase=float(ms%200000)/200.0f;
    const float rank=float((ms/53)&0x0fu);
    std::array<Color,64> frame{};
    for (int row=0;row<8;++row) for (int column=0;column<8;++column) {
        const float h=rainbow_wrap(phase*0.13f+float(column)*0.18f+float(row)*0.14f+rank*0.083f);
        frame[row*8+column]={entry_rainbow_channel(h,0.0f),entry_rainbow_channel(h,0.333f),entry_rainbow_channel(h,0.667f)};
    }
    return frame;
}
}
