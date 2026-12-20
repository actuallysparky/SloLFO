#pragma once
#include <cstdint>
#include "state_journal.hpp"

namespace slolfo {
constexpr uint64_t storage_warning_fade_start_us = 7'000'000;
constexpr uint64_t storage_warning_fade_end_us = 10'000'000;

// Active storage faults override all boot warnings. Amber and magenta
// crossfade into the ordinary bottom-right display pixel.
template<class Color>
Color storage_indicator(Color base, bool fault, BootResult boot, uint64_t age_us) {
    if (fault) return {28,0,0};
    if ((boot!=BootResult::Recovered && boot!=BootResult::Corrupt)
            || age_us>=storage_warning_fade_end_us) return base;
    const Color warning = boot==BootResult::Recovered ? Color{28,12,0} : Color{28,0,28};
    if (age_us<=storage_warning_fade_start_us) return warning;
    constexpr uint64_t width=storage_warning_fade_end_us-storage_warning_fade_start_us;
    const uint64_t remain=storage_warning_fade_end_us-age_us;
    const auto blend=[remain](uint8_t underlying,uint8_t overlay) {
        return uint8_t((underlying*(width-remain)+overlay*remain+width/2)/width);
    };
    return {blend(base.r,warning.r),blend(base.g,warning.g),blend(base.b,warning.b)};
}
}
