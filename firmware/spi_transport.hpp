#pragma once
#include <cstdint>
#include <cstddef>
namespace slolfo {
// Shared by RP2350 hardware and the stalled-peripheral host tests.
template<class Hardware> class BoundedSpi {
    Hardware &hw;
    uint64_t deadline = 0;
    bool faulted = false;
    bool alive() { hw.service(); return hw.now() < deadline; }
    bool abort() { hw.deselect(); hw.reset(); faulted = true; return false; }
public:
    explicit BoundedSpi(Hardware &h) : hw(h) {}
    void budget(uint64_t us) { deadline = hw.now() + us; }
    bool transaction(const uint8_t *tx, uint8_t *rx, size_t n) {
        if (faulted) return false;
        if (!alive()) return abort();
        hw.select();
        for (size_t i = 0; i < n; ++i) {
            while (!hw.writable()) if (!alive()) return abort();
            if (!alive()) return abort();
            hw.send(tx[i]);
            while (!hw.readable()) if (!alive()) return abort();
            rx[i] = hw.receive();
        }
        while (hw.busy()) if (!alive()) return abort();
        hw.deselect();
        if (!alive()) return abort();
        return true;
    }
};
} // namespace slolfo
