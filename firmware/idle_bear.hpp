#pragma once

#include "../experiments/bear-demo/bear.hpp"

namespace slolfo {
class IdleBear {
    static constexpr uint64_t IdleUs = 24ULL * 60 * 60 * 1000000;
    static constexpr uint64_t TapWindowUs = 2000000;
    static constexpr uint64_t TapReleaseUs = 100000;
    static constexpr float LightTapG = 0.14f;
    static constexpr float HeavyTapG = 0.65f;

    bear::Animation animation_;
    uint64_t last_activity_ = 0;
    uint64_t first_tap_ = 0;
    uint64_t above_threshold_since_ = 0;
    uint64_t released_since_ = 0;
    unsigned taps_ = 0;
    bool visible_ = false;
    bool tap_latched_ = false;

public:
    bool visible() const { return visible_; }

    void activity(uint64_t now) {
        last_activity_ = now;
        visible_ = false;
    }

    void sample(uint64_t now, uint64_t quiet_ms, float residual_g) {
        if (!visible_) {
            if (now - last_activity_ < IdleUs || quiet_ms < IdleUs / 1000) return;
            visible_ = true;
            animation_ = {};
            taps_ = 0;
            tap_latched_ = false;
            above_threshold_since_ = released_since_ = 0;
            return;
        }

        // Check strong motion even during the light-tap release interval.
        if (residual_g >= HeavyTapG) {
            activity(now);
            return;
        }
        if (tap_latched_) {
            if (residual_g >= 0.06f) released_since_ = 0;
            else if (!released_since_) released_since_ = now;
            else if (now - released_since_ >= TapReleaseUs) tap_latched_ = false;
            return;
        }
        if (residual_g < LightTapG) {
            above_threshold_since_ = 0;
            return;
        }
        if (!above_threshold_since_) above_threshold_since_ = now;
        if (now - above_threshold_since_ < 2000) return;

        tap_latched_ = true;
        above_threshold_since_ = released_since_ = 0;
        if (!taps_ || now - first_tap_ >= TapWindowUs) {
            first_tap_ = now;
            taps_ = 0;
            animation_.wake(now);
        }
        if (++taps_ == 3) activity(now);
    }

    bear::Frame frame(uint64_t now) {
        const auto pose = animation_.pose(now, bear::Breath::Muzzle);
        return bear::render(pose, 0, 0);
    }
};
} // namespace slolfo
