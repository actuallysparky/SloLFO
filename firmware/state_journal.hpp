#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstddef>

namespace slolfo {
constexpr uint64_t SECOND_US = 1000000ULL;
constexpr uint64_t PERIOD_MIN_US = 60 * SECOND_US;
constexpr uint64_t PERIOD_MAX_US = 64ULL * 30 * 86400 * SECOND_US;
constexpr size_t SLOT_BYTES = 256, SLOT_COUNT = 32, FRAM_BYTES = SLOT_BYTES * SLOT_COUNT;
constexpr size_t CRC_OFFSET = 248, COMMIT_OFFSET = 252;
constexpr uint32_t MAGIC = 0x33464c53, COMMIT = 0xc35aa53c; // SLF3; independent of SLF2 flash.
constexpr bool FACTORY_BIPOLAR = true;
using Record = std::array<uint8_t, SLOT_BYTES>;
struct State {
    uint64_t period_us = PERIOD_MIN_US;
    uint32_t phase_q32 = 0;
    bool bipolar = FACTORY_BIPOLAR;
    uint8_t selected_unit = 0;
};
inline bool valid_state(const State &s) {
    return s.period_us >= PERIOD_MIN_US && s.period_us <= PERIOD_MAX_US && s.selected_unit < 4;
}
inline void put(uint8_t *p, uint64_t v, size_t n) {
    for (size_t i = 0; i < n; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
inline uint64_t get(const uint8_t *p, size_t n) {
    uint64_t v = 0;
    for (size_t i = 0; i < n; ++i) v |= uint64_t(p[i]) << (8 * i);
    return v;
}
inline uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t crc = 0xffffffff;
    for (size_t i = 0; i < n; ++i) {
        crc ^= p[i];
        for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
    }
    return ~crc;
}
inline Record encode(const State &s, uint64_t sequence) {
    Record r{};
    put(r.data(), MAGIC, 4); put(r.data() + 4, 1, 2); put(r.data() + 6, SLOT_BYTES, 2);
    put(r.data() + 8, sequence, 8); put(r.data() + 16, s.period_us, 8);
    put(r.data() + 24, s.phase_q32, 4); r[28] = s.bipolar; r[29] = s.selected_unit;
    put(r.data() + CRC_OFFSET, crc32(r.data(), CRC_OFFSET), 4);
    put(r.data() + COMMIT_OFFSET, COMMIT, 4);
    return r;
}
inline bool decode(const Record &r, State &s, uint64_t &sequence) {
    if (get(r.data(), 4) != MAGIC || get(r.data() + 4, 2) != 1 ||
        get(r.data() + 6, 2) != SLOT_BYTES || get(r.data() + COMMIT_OFFSET, 4) != COMMIT ||
        r[28] > 1 || r[29] > 3 ||
        get(r.data() + CRC_OFFSET, 4) != crc32(r.data(), CRC_OFFSET)) return false;
    State candidate{get(r.data() + 16, 8), uint32_t(get(r.data() + 24, 4)), r[28] != 0, r[29]};
    if (!valid_state(candidate)) return false;
    s = candidate; sequence = get(r.data() + 8, 8); return true;
}
inline bool newer(uint64_t a, uint64_t b) {
    const uint64_t delta = a - b;
    return delta != 0 && delta < (uint64_t(1) << 63);
}
inline uint32_t phase_at(const State &s, uint64_t anchor, uint64_t now) {
    const uint64_t remainder = (now - anchor) % s.period_us;
    return s.phase_q32 + uint32_t(double(remainder) * 4294967296.0 / double(s.period_us));
}
enum class BootResult { Empty, Restored, Recovered, Corrupt, IoError };

// Store read/write operations return false on deadline, bus, or verification failure.
// The caller bounds the whole scan/append, and does not retry a failed append until reboot.
template<class Store> class Journal {
    Store &store;
    int newest_slot = -1;
    uint64_t sequence = 0;
    bool usable = false;
public:
    explicit Journal(Store &s) : store(s) {}
    BootResult scan(State &state) {
        newest_slot = -1; sequence = 0; usable = false;
        bool bad = false;
        State restored;
        for (size_t slot = 0; slot < SLOT_COUNT; ++slot) {
            Record r;
            if (!store.read(slot * SLOT_BYTES, r.data(), r.size())) return BootResult::IoError;
            State s; uint64_t seq;
            if (decode(r, s, seq)) {
                if (newest_slot < 0 || newer(seq, sequence)) {
                    newest_slot = int(slot); sequence = seq; restored = s;
                }
            } else if (!std::all_of(r.begin(), r.end(), [](uint8_t b) { return b == 0; }) &&
                       !std::all_of(r.begin(), r.end(), [](uint8_t b) { return b == 0xff; })) bad = true;
        }
        usable = true;
        if (newest_slot >= 0) { state = restored; return bad ? BootResult::Recovered : BootResult::Restored; }
        state = State{};
        return bad ? BootResult::Corrupt : BootResult::Empty;
    }
    bool append(const State &state) {
        if (!usable || !valid_state(state)) return false;
        // Latch any transport failure. A commit may have completed despite a lost reply.
        // Reboot/scan is required before deciding which record can safely be recycled.
        usable = false;
        const size_t next = newest_slot < 0 ? 0 : (size_t(newest_slot) + 1) % SLOT_COUNT;
        const size_t address = next * SLOT_BYTES;
        const uint8_t invalid[4]{};
        uint8_t check[4];
        if (!store.write(address + COMMIT_OFFSET, invalid, 4) ||
            !store.read(address + COMMIT_OFFSET, check, 4) || get(check, 4) != 0) return false;
        const Record r = encode(state, sequence + 1);
        Record back{};
        if (!store.write(address, r.data(), COMMIT_OFFSET) ||
            !store.read(address, back.data(), COMMIT_OFFSET) ||
            !std::equal(r.begin(), r.begin() + COMMIT_OFFSET, back.begin())) return false;
        if (!store.write(address + COMMIT_OFFSET, r.data() + COMMIT_OFFSET, 4) ||
            !store.read(address, back.data(), back.size())) return false;
        State verified; uint64_t seq;
        if (!decode(back, verified, seq) || back != r) return false;
        newest_slot = int(next); sequence = seq; usable = true; return true;
    }
};

struct Cadence {
    uint64_t next;
    explicit Cadence(uint64_t start) : next(start + SECOND_US) {}
    bool due(uint64_t now) {
        if (now < next) return false;
        // Absolute cadence; missed periods are skipped, never replayed in a burst.
        next += ((now - next) / SECOND_US + 1) * SECOND_US;
        return true;
    }
};
} // namespace slolfo
