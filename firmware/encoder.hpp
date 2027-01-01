#pragma once
#include <cstdint>
#include <algorithm>
namespace slolfo {
inline uint64_t step_period(uint64_t period, int direction, uint64_t minimum,
                            uint64_t maximum, uint64_t step) {
    if (period < minimum) return minimum;
    if (period > maximum) return maximum;
    return uint64_t(std::clamp(int64_t(period) + direction * int64_t(step),
                              int64_t(minimum), int64_t(maximum)));
}
struct EncoderInput {
    uint8_t prev=3;
    int accum=0;
    bool raw_press=false, pressed=false, press_eligible=false;
    bool turned_during_press=false, mode_switched=false;
    uint64_t raw_change_us=0, press_us=0;

    bool waiting_for_release = false;
    void cancel_for_update() {
        *this = EncoderInput{};
        waiting_for_release = true;
    }

    template<class Select, class Turn>
    void tick(uint64_t now, uint8_t ab, bool raw, uint8_t &selected_unit,
              bool &bipolar, bool &mode_hold_preview, Select select, Turn turn) {
        if (waiting_for_release) {
            // Discard all movement across the polling gap. Require a stable
            // release after polling resumes, even if the button is already up.
            prev = ab;
            if (raw || !raw_change_us) raw_change_us = now;
            if (!raw && now - raw_change_us >= 30000) waiting_for_release = false;
            return;
        }
        // Associate a detent with the raw press even before it qualifies.
        // Keep cancellation through contact bounce until a stable release.
        if (raw!=raw_press) {
            if (raw && !pressed && now-raw_change_us>=30000) turned_during_press=false;
            raw_press=raw;
            raw_change_us=now;
        }
        static constexpr int8_t transitions[16]={0,-1,1,0, 1,0,0,-1, -1,0,0,1, 0,1,-1,0};
        accum+=transitions[(prev<<2)|ab]; prev=ab;
        if (accum>=4 || accum<=-4) {
            int dir=accum>0?1:-1; accum=0;
            if (raw_press || pressed || (raw_change_us && now-raw_change_us<30000)) {
                turned_during_press=true;
                mode_hold_preview=false;
            }
            turn(dir,now);
        }
        if (raw_press!=pressed && now-raw_change_us>=30000) {
            pressed=raw_press;
            if (pressed) {
                press_us=raw_change_us; press_eligible=true;
                mode_switched=false;
            } else {
                mode_hold_preview=false;
                if (press_eligible && !turned_during_press &&
                    raw_change_us-press_us<500000) {
                    selected_unit=(selected_unit+1)%4;
                    select(now);
                }
                press_eligible=false;
                turned_during_press=false;
            }
        }
        if (pressed && press_eligible && !turned_during_press) {
            // Stop the hold clock on the release edge, even if the next
            // sample arrives after the threshold during release debounce.
            const uint64_t held=(raw_press ? now : raw_change_us)-press_us;
            mode_hold_preview=held>=500000;
            if (held>=2000000 && !mode_switched) {
                bipolar=!bipolar; mode_switched=true;
            }
        }
    }
};
} // namespace slolfo
