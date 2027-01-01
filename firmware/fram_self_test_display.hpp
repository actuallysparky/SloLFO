#pragma once
#include <array>
#include <cstdint>

namespace slolfo {
constexpr uint64_t fram_check_duration_us = 3'000'000;
// Full-screen check, with the same brightness ceiling as the normal display.
template<class Color>
bool fram_self_test_check(std::array<Color, 64> &frame, bool first_pass,
                         bool storage_fault, uint64_t boot_age_us,
                         bool control_feedback = false) {
    if (control_feedback) return false;
    if (!first_pass || storage_fault || boot_age_us >= fram_check_duration_us) return false;
    constexpr uint8_t rows[8] = {0x00, 0x03, 0x06, 0x8c, 0xd8, 0x70, 0x20, 0x00};
    frame.fill(Color{0, 0, 0});
    for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x)
        if (rows[y] & (0x80u >> x)) frame[y * 8 + x] = {0, 28, 0};
    return true;
}
}
