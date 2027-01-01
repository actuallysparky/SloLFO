#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace slolfo {
// Both ranges use half duty for nominal zero, including during a MIDI update.
constexpr uint16_t zero_cv_duty = 2048;
inline std::array<uint16_t, 3> duties(uint32_t phase, bool bipolar) {
    const double p = double(phase) / 4294967296.0;
    const double sine = 0.5 + 0.5 * std::sin(6.283185307179586 * p);
    const double triangle = p < 0.25 ? 0.5 + 2 * p : (p < 0.75 ? 1.5 - 2 * p : 2 * p - 1.5);
    const auto duty = [bipolar](double v) {
        return uint16_t(std::clamp(std::lround((bipolar ? v : 0.5 + 0.5 * v) * 4095), 0L, 4095L));
    };
    return {duty(sine), duty(triangle), duty(p < 0.5 ? 1.0 : 0.0)};
}
} // namespace slolfo
