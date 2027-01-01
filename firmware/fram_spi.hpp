#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include "state_journal.hpp"

namespace slolfo {
// Exact MB85RS64V protocol (RAMXEED DS501-00015-6v2-E, pp.5–10).
// Bus transaction includes CS handling and a shared operation deadline.
template<class Bus> class Fram {
    Bus &bus;
    // A transaction may service the encoder, which never re-enters FRAM.
    // Keep the two full-size transfers off the core stack.
    std::array<uint8_t, SLOT_BYTES + 3> tx{}, rx{};
    bool command(uint8_t op) { uint8_t reply; return bus.transaction(&op, &reply, 1); }
    bool status(uint8_t &value) {
        const uint8_t tx[2]{0x05, 0}; uint8_t rx[2];
        if (!bus.transaction(tx, rx, 2)) return false;
        value = rx[1]; return (value & 1) == 0;
    }
public:
    explicit Fram(Bus &b) : bus(b) {}
    bool probe() {
        const uint8_t tx[5]{0x9f, 0, 0, 0, 0}; uint8_t rx[5];
        if (!bus.transaction(tx, rx, 5) || rx[1] != 0x04 || rx[2] != 0x7f ||
            rx[3] != 0x03 || rx[4] != 0x02) return false;
        uint8_t sr;
        // Do not silently change nonvolatile write protection. Report a protected device.
        return command(0x04) && status(sr) && (sr & 0x0e) == 0;
    }
    bool read(size_t address, uint8_t *out, size_t n) { return read_memory(address, out, n); }
    bool write(size_t address, const uint8_t *data, size_t n) {
        if (n == 0 || n > SLOT_BYTES || address >= FRAM_BYTES || n > FRAM_BYTES - address) return false;
        uint8_t sr;
        if (!status(sr) || (sr & 0x0c) || !command(0x06) || !status(sr) || (sr & 0x0e) != 2) return false;
        tx[0] = 0x02; tx[1] = uint8_t(address >> 8); tx[2] = uint8_t(address);
        std::copy_n(data, n, tx.data() + 3);
        if (!bus.transaction(tx.data(), rx.data(), n + 3)) return false;
        return status(sr) && (sr & 0x0e) == 0; // WEL resets at WRITE's rising CS.
    }
private:
    bool read_memory(size_t address, uint8_t *out, size_t n) {
        if (n == 0 || n > SLOT_BYTES || address >= FRAM_BYTES || n > FRAM_BYTES - address) return false;
        tx.fill(0);
        tx[0] = 0x03; tx[1] = uint8_t(address >> 8); tx[2] = uint8_t(address);
        if (!bus.transaction(tx.data(), rx.data(), n + 3)) return false;
        std::copy_n(rx.data() + 3, n, out); return true;
    }
};
} // namespace slolfo
