#include "state_journal.hpp"
#include "fram_spi.hpp"
#include "encoder.hpp"
#include "idle_bear.hpp"
#include "waveforms.hpp"
#include "spi_transport.hpp"
#include <cassert>
#include <cstring>
#include <functional>
#include <iostream>
#include <limits>
using namespace slolfo;

struct Memory {
    std::array<uint8_t, FRAM_BYTES> bytes{};
    int remaining = -1;
    int count = 0;
    bool ignore_write = false;
    std::function<void()> service;
    bool byte() {
        if (remaining == 0) return false;
        if (remaining > 0) --remaining;
        ++count; return true;
    }
    bool read(size_t a, uint8_t *p, size_t n) {
        assert(a + n <= bytes.size());
        for (size_t i = 0; i < n; ++i) { if (!byte()) return false; p[i] = bytes[a + i]; }
        if (service) service();
        return true;
    }
    bool write(size_t a, const uint8_t *p, size_t n) {
        assert(a + n <= bytes.size());
        for (size_t i = 0; i < n; ++i) { if (!byte()) return false; if (!ignore_write) bytes[a + i] = p[i]; }
        if (service) service();
        return true;
    }
};
void install(Memory &m, size_t slot, State s, uint64_t seq) {
    auto r = encode(s, seq); std::copy(r.begin(), r.end(), m.bytes.begin() + slot * SLOT_BYTES);
}
bool equal(State a, State b) {
    return a.period_us == b.period_us && a.phase_q32 == b.phase_q32 &&
        a.bipolar == b.bipolar && a.selected_unit == b.selected_unit;
}
void codec_tests() {
    State s{PERIOD_MAX_US, 0xfedcba98, true, 3}, out; uint64_t seq;
    const auto r = encode(s, UINT64_MAX);
    assert(decode(r, out, seq) && equal(s, out) && seq == UINT64_MAX);
    assert(r[0] == 'S' && r[1] == 'L' && r[2] == 'F' && r[3] == '3');
    for (size_t i = 0; i < r.size(); ++i) for (unsigned bit = 0; bit < 8; ++bit) {
        auto corrupt = r; corrupt[i] ^= 1u << bit; assert(!decode(corrupt, out, seq));
    }
    for (int field = 0; field < 6; ++field) {
        auto invalid = r;
        if (field == 0) put(invalid.data() + 16, PERIOD_MIN_US - 1, 8);
        if (field == 1) put(invalid.data() + 16, PERIOD_MAX_US + 1, 8);
        if (field == 2) invalid[28] = 2;
        if (field == 3) invalid[29] = 4;
        if (field == 4) put(invalid.data() + 6, 255, 2);
        if (field == 5) put(invalid.data() + 4, 2, 2);
        put(invalid.data() + CRC_OFFSET, crc32(invalid.data(), CRC_OFFSET), 4);
        assert(!decode(invalid, out, seq));
    }
    assert(newer(0, UINT64_MAX) && !newer(UINT64_MAX, 0) && !newer(7, 7));
    assert(!newer(uint64_t(1) << 63, 0));
}
void recovery_tests() {
    State old{PERIOD_MIN_US, 0xabcdef12, false, 1}, next{PERIOD_MAX_US, 0x12345678, true, 3};
    // Recycle an already committed slot, not just blank memory. Newest is slot31.
    Memory baseline;
    for (size_t i = 0; i < SLOT_COUNT; ++i) install(baseline, i, old, i + 1);
    State restored;
    auto complete = baseline; Journal<Memory> full(complete);
    assert(full.scan(restored) == BootResult::Restored);
    complete.count = 0; assert(full.append(next)); const int transfer_bytes = complete.count;
    assert(transfer_bytes == 772);
    for (int cut = 0; cut <= transfer_bytes; ++cut) {
        auto m = baseline; Journal<Memory> writing(m); assert(writing.scan(restored) == BootResult::Restored);
        m.remaining = cut;
        const bool ok = writing.append(next);
        assert(ok == (cut == transfer_bytes));
        m.remaining = -1; Journal<Memory> reboot(m);
        auto result = reboot.scan(restored);
        assert(result == BootResult::Restored || result == BootResult::Recovered);
        // New record may be durable even if the final readback was interrupted.
        assert(equal(restored, cut >= 516 ? next : old));
        if (!ok) assert(!writing.append(next)); // uncertain state requires reboot/scan
    }
    Memory m; Journal<Memory> j(m);
    assert(j.scan(restored) == BootResult::Empty && equal(restored, State{}));
    assert(restored.bipolar && restored.period_us == PERIOD_MIN_US);
    Memory saved_unipolar;
    install(saved_unipolar, 0, old, 1);
    Journal<Memory> restore_unipolar(saved_unipolar);
    assert(restore_unipolar.scan(restored) == BootResult::Restored);
    assert(!restored.bipolar && equal(restored, old));

    m.bytes.fill(0xff); assert(j.scan(restored) == BootResult::Empty);
    m.bytes[0] = 0x53; assert(j.scan(restored) == BootResult::Corrupt);
    m.remaining = 0; assert(j.scan(restored) == BootResult::IoError && !j.append(next));
    m = Memory{}; install(m, 9, old, UINT64_MAX); install(m, 10, next, 0);
    assert(j.scan(restored) == BootResult::Restored && equal(restored, next));
    for (int i = 0; i < 100; ++i) { next.phase_q32 = i; assert(j.append(next)); }
    Journal<Memory> reboot(m); assert(reboot.scan(restored) == BootResult::Restored && equal(restored, next));
    // Rejected invalidation cannot lead to body overwrite; previous newest survives.
    m = baseline; assert(j.scan(restored) == BootResult::Restored); m.ignore_write = true;
    assert(!j.append(next)); m.ignore_write = false;
    assert(reboot.scan(restored) == BootResult::Restored && equal(restored, old));
    // Callback changes live controls midway through the write. Saved snapshot is coherent.
    m = Memory{}; assert(j.scan(restored) == BootResult::Empty);
    State live = old, snapshot = live;
    m.service = [&] { live = next; };
    assert(j.append(snapshot)); m.service = {};
    assert(reboot.scan(restored) == BootResult::Restored && equal(restored, old));
    std::cout << "773 byte-boundary cuts, recycled ring, fault latch, CRC and coherent snapshots passed\n";
}

struct DeviceBus {
    Memory memory;
    uint8_t sr = 0;
    bool wrong_id = false, ignore_wren = false;
    int transactions = 0, fail_at = -1;
    bool transaction(const uint8_t *tx, uint8_t *rx, size_t n) {
        if (transactions++ == fail_at) return false;
        std::fill_n(rx, n, 0);
        switch (tx[0]) {
        case 0x9f: assert(n == 5); rx[1] = wrong_id ? 0xff : 4; rx[2] = 0x7f; rx[3] = 3; rx[4] = 2; return true;
        case 0x04: assert(n == 1); sr &= ~2; return true;
        case 0x06: assert(n == 1); if (!ignore_wren) sr |= 2; return true;
        case 0x05: assert(n == 2); rx[1] = sr; return true;
        case 0x03: assert(n > 3); return memory.read((size_t(tx[1]) << 8) | tx[2], rx + 3, n - 3);
        case 0x02: assert(n > 3 && (sr & 0x0e) == 2); sr &= ~2;
            return memory.write((size_t(tx[1]) << 8) | tx[2], tx + 3, n - 3);
        default: assert(false); return false;
        }
    }
};
void protocol_tests() {
    DeviceBus b; Fram<DeviceBus> f(b); assert(f.probe());
    uint8_t v = 0x95, back = 0;
    assert(f.write(8191, &v, 1) && f.read(8191, &back, 1) && back == v);
    assert(!f.read(8192, &back, 1) && !f.read(8191, &back, 2));
    assert(!f.write(0, &v, 0) && !f.write(0, &v, 257));
    b.sr = 4; assert(!f.probe() && !f.write(0, &v, 1));
    b.sr = 0; b.wrong_id = true; assert(!f.probe()); b.wrong_id = false;
    b.ignore_wren = true; assert(!f.write(0, &v, 1));
    b.ignore_wren = false;
    for (int cut = 0; cut < 5; ++cut) {
        b.transactions = 0; b.fail_at = cut; assert(!f.write(0, &v, 1));
    }
    b.fail_at = -1;
    assert(f.probe()); Journal<Fram<DeviceBus>> j(f); State state;
    // Existing one-byte non-journal data is explicitly reported as corrupt.
    assert(j.scan(state) == BootResult::Corrupt);
    assert(j.append(State{})); assert(j.scan(state) == BootResult::Recovered);
    std::cout << "MB85RS64V ID/protection/WEL/opcodes/addresses and injected bus failures passed\n";
}
struct StalledHardware {
    uint64_t time = 0;
    int stall = 0, services = 0, sends = 0, resets = 0;
    bool selected = false;
    uint64_t now() { return time; }
    void service() { ++time; ++services; }
    void select() { selected = true; }
    void deselect() { selected = false; }
    bool writable() { return stall != 1; }
    bool readable() { return stall != 2; }
    bool busy() { return stall == 3; }
    void send(uint8_t) { ++sends; }
    uint8_t receive() { return 0x95; }
    void reset() { ++resets; }
};
void timeout_tests() {
    const uint8_t tx[2]{0, 0}; uint8_t rx[2];
    for (int stall = 1; stall <= 3; ++stall) {
        StalledHardware hw; hw.stall = stall; BoundedSpi<StalledHardware> bus(hw);
        bus.budget(20); assert(!bus.transaction(tx, rx, 2));
        assert(hw.time == 20 && hw.services == 20 && !hw.selected && hw.resets == 1);
        const int sends = hw.sends; hw.stall = 0; bus.budget(20);
        assert(!bus.transaction(tx, rx, 2) && hw.sends == sends); // no implicit retry
        BoundedSpi<StalledHardware> reboot(hw); reboot.budget(20);
        assert(reboot.transaction(tx, rx, 2) && !hw.selected && rx[0] == 0x95);
    }
    StalledHardware hw; BoundedSpi<StalledHardware> bus(hw); bus.budget(0);
    assert(!bus.transaction(tx, rx, 2) && hw.sends == 0 && !hw.selected);
    std::cout << "TX/RX/busy deadline stalls deassert CS, reset, service controls and latch fault; reboot recovers\n";
}
void timing_waveform_tests() {
    Cadence c(100);
    assert(!c.due(1000099) && c.due(1000100) && !c.due(1000100));
    assert(c.due(4500100) && c.next == 5000100 && !c.due(4500100));
    State s{PERIOD_MAX_US, 0x80000000, true, 3};
    assert(phase_at(s, 100, 100 + s.period_us) == s.phase_q32);
    assert(phase_at(s, 100, 100 + s.period_us / 4) == 0xc0000000);
    s.period_us = PERIOD_MIN_US;
    assert(phase_at(s, 0, PERIOD_MIN_US / 2) == 0);
    const uint64_t t = 12345678;
    s.phase_q32 = phase_at(s, 0, t); const auto preserved = s.phase_q32;
    s.period_us = PERIOD_MAX_US; assert(phase_at(s, t, t) == preserved);
    auto high = duties(0x40000000, true), low = duties(0xc0000000, true);
    assert(high[0] == 4095 && high[1] == 4095 && high[2] == 4095);
    assert(low[0] == 0 && low[1] == 0 && low[2] == 0);
    low = duties(0xc0000000, false); assert(low[0] == 2048 && low[1] == 2048 && low[2] == 2048);
    for (uint64_t p = 0; p < (1ULL << 32); p += 10000000) {
        for (bool bi : {false, true}) for (auto v : duties(uint32_t(p), bi)) assert(v <= 4095 && (bi || v >= 2048));
    }
    // Nonzero write latency makes restored snapshot age >1s just before next commit.
    // This deliberately documents the residual acceptance gap, not a relaxed requirement.
    const uint64_t snapshot = SECOND_US, next_commit = 2 * SECOND_US + 6000;
    assert(next_commit - 1 - snapshot > SECOND_US);
    std::cout << "Absolute cadence, phase freeze/reanchor and shared UNI/BI waveforms passed; strict1s age remains open\n";
}
void encoder_tests() {
    const uint64_t day = 86400 * SECOND_US, month = 30 * day;
    const uint64_t minimum[4]{PERIOD_MIN_US, 3600 * SECOND_US, day, month};
    const uint64_t maximum[4]{3600 * SECOND_US, day, 64 * day, PERIOD_MAX_US};
    const uint64_t step[4]{60 * SECOND_US, 3600 * SECOND_US, day / 2, month};
    for (int u = 0; u < 4; ++u) {
        assert(step_period(minimum[u], -1, minimum[u], maximum[u], step[u]) == minimum[u]);
        assert(step_period(maximum[u], 1, minimum[u], maximum[u], step[u]) == maximum[u]);
        assert(step_period(minimum[u], 1, minimum[u], maximum[u], step[u]) == minimum[u] + step[u]);
        assert(step_period(1, 1, minimum[u], maximum[u], step[u]) == minimum[u]);
        assert(step_period(PERIOD_MAX_US + 1, -1, minimum[u], maximum[u], step[u]) == maximum[u]);
    }
    EncoderInput e; uint8_t unit = 0; bool bi = false, preview = false; int selects = 0, turns = 0;
    auto tick = [&](uint64_t now, uint8_t ab, bool pressed) {
        e.tick(now, ab, pressed, unit, bi, preview, [&](uint64_t) { ++selects; }, [&](int, uint64_t) { ++turns; });
    };
    tick(0, 3, true); tick(10000, 3, false); tick(20000, 3, true);
    tick(50000, 3, true); assert(e.pressed && !preview);
    tick(100000, 3, false); tick(130000, 3, false); assert(unit == 1 && selects == 1);
    tick(200000, 3, true); tick(230000, 3, true);
    // The 30 ms qualification delay is part of the physical hold time.
    tick(699999, 3, true); assert(!preview && !bi);
    tick(700000, 3, true); assert(preview && !bi);
    tick(2199999, 3, true); assert(preview && !bi);
    tick(2200000, 3, true); assert(preview && bi);
    tick(5000000, 3, true); assert(bi);
    tick(5100000, 3, false); tick(5130000, 3, false); assert(!preview && selects == 1);
    tick(6000000, 3, true); tick(6030000, 3, true);
    tick(6032000, 2, true); tick(6034000, 0, true); tick(6036000, 1, true); tick(6038000, 3, true);
    assert(turns == 1 && !preview);
    tick(8500000, 3, true); assert(bi && !preview);
    tick(8600000, 3, false); tick(8630000, 3, false); assert(selects == 1);
    // Replay a full detent before, across and after press qualification.
    // The review reproduced the first two sequences at 2 ms sampling.
    for (uint64_t start : {0ULL, 4000ULL, 24000ULL, 26000ULL, 30000ULL, 520000ULL, 1994000ULL}) {
        for (bool reverse : {false, true}) {
            e = EncoderInput{};
            bi = preview = false;
            unit = 0;
            selects = turns = 0;
            const uint8_t forward[]{2, 0, 1, 3};
            const uint8_t backward[]{1, 0, 2, 3};
            for (uint64_t t = 0; t <= 2140000; t += 2000) {
                uint8_t ab = 3;
                if (t >= start && t < start + 8000)
                    ab = (reverse ? backward : forward)[(t - start) / 2000];
                tick(t, ab, t < 2100000);
            }
            assert(turns == 1 && !selects && !bi && !preview);
        }
    }
    for (uint64_t release : {498000ULL, 500000ULL, 1998000ULL, 2000000ULL, 2002000ULL}) {
        e = EncoderInput{};
        bi = preview = false;
        unit = 0;
        selects = turns = 0;
        for (uint64_t t = 0; t <= release + 30000; t += 2000) tick(t, 3, t < release);
        assert(bi == (release >= 2000000));
        assert(selects == (release < 500000) && !preview && !turns);
    }
    // A bounced contact must not clear a detent latched during qualification.
    e = EncoderInput{};
    bi = preview = false;
    selects = turns = 0;
    tick(0, 3, true);
    tick(4000, 2, true); tick(6000, 0, true); tick(8000, 1, true); tick(10000, 3, true);
    tick(12000, 3, false); tick(14000, 3, true); tick(44000, 3, true);
    tick(2200000, 3, true);
    assert(turns == 1 && !bi && !preview);
    tick(2300000, 3, false); tick(2330000, 3, false);
    tick(2400000, 3, true); tick(2430000, 3, true);
    tick(2500000, 3, false); tick(2530000, 3, false);
    assert(selects == 1 && !bi);
    // An unqualified press with a turn must not cancel a later, separate hold.
    e = EncoderInput{};
    bi = preview = false;
    selects = turns = 0;
    tick(0, 3, true); tick(4000, 2, true); tick(6000, 0, true);
    tick(8000, 1, true); tick(10000, 3, true); tick(12000, 3, false);
    tick(100000, 3, true); tick(130000, 3, true); tick(2100000, 3, true);
    assert(turns == 1 && !selects && bi && preview);
    for (bool held : {false, true}) {
        e = EncoderInput{};
        bi = false;
        unit = 0;
        selects = turns = 0;
        tick(0, 3, true);
        tick(30000, 3, true);
        tick(32000, 2, true);
        e.cancel_for_update();
        tick(3000000, 0, held);
        tick(5100000, 1, held);
        tick(5200000, 3, false);
        tick(5230000, 3, false);
        assert(!bi && !preview && !selects && !turns && !e.waiting_for_release);
        tick(5240000, 3, true);
        tick(5270000, 3, true);
        tick(5340000, 3, false);
        tick(5370000, 3, false);
        assert(selects == 1 && unit == 1 && !bi);
    }
    assert(zero_cv_duty == duties(0xc0000000, false)[2]);
    assert(zero_cv_duty == duties(0, true)[0]);
    std::cout << "Encoder debounce, tap,500ms preview,2s toggle once and turn cancellation passed\n";
}
void idle_bear_tests() {
    constexpr uint64_t day = 86400000000;
    constexpr uint64_t quiet = day / 1000;
    slolfo::IdleBear dream;
    dream.sample(day - 1, quiet, 0);
    assert(!dream.visible());
    dream.sample(day, quiet - 1, 0);
    assert(!dream.visible());
    dream.sample(day, quiet, 0);
    assert(dream.visible());

    auto tap = [&](uint64_t at) {
        dream.sample(at, 0, 0.20f);
        dream.sample(at + 2000, 0, 0.20f);
        dream.sample(at + 10000, 0, 0);
        dream.sample(at + 110000, 0, 0);
    };
    const uint64_t first = day + 200000;
    tap(first);
    const auto frame = dream.frame(first + 120000);
    assert(dream.visible() && frame[3 * 8 + 5].r > 0); // Peek's lit eye
    const auto asleep = dream.frame(first + 9500000);
    assert(dream.visible() && asleep[3 * 8 + 5].r == 0);

    // A later sequence starts fresh. A sustained pulse counts once.
    const uint64_t second = first + 10000000;
    dream.sample(second, 0, 0.20f);
    for (uint64_t dt = 2000; dt <= 300000; dt += 2000) dream.sample(second + dt, 0, 0.20f);
    dream.sample(second + 302000, 0, 0);
    dream.sample(second + 402000, 0, 0);
    tap(second + 500000);
    assert(dream.visible());
    tap(second + 900000);
    assert(!dream.visible());
    const uint64_t exit = second + 902000;
    dream.sample(exit + day - 1, quiet, 0);
    assert(!dream.visible());
    dream.sample(exit + day, quiet, 0);
    assert(dream.visible());
    dream.sample(exit + day + 2000, 0, 0.80f);
    assert(!dream.visible());
    dream.sample(exit + day * 2 + 2000, quiet, 0);
    assert(dream.visible());
    dream.activity(exit + day * 2 + 3000);
    assert(!dream.visible());

    // Exercise the same stillness signal used by the firmware over a full day,
    // advancing simulated time in steps within the detector's sample-gap limit.
    bear::MotionDetector motion;
    slolfo::IdleBear stationary;
    const bear::Vec level{0, 0, 1};
    constexpr uint64_t start = 100000;
    for (uint64_t now = start; now < start + day; now += 100000) {
        motion.update(level, now);
        stationary.sample(now, motion.quiet_ms(now), motion.residual);
    }
    assert(!stationary.visible());
    motion.update({0.2f, 0, 1}, start + day);
    stationary.sample(start + day, motion.quiet_ms(start + day), motion.residual);
    assert(!stationary.visible());
    for (uint64_t now = start + day + 100000; now <= start + 2 * day + 5000000; now += 100000) {
        motion.update(level, now);
        const auto still_ms = motion.quiet_ms(now);
        stationary.sample(now, still_ms, motion.residual);
        assert(stationary.visible() == (still_ms >= quiet));
    }
    assert(stationary.visible());
    std::cout << "24-hour idle, gentle wake, tap sequence, heavy tap and encoder exit passed\n";
}

int main() {
    codec_tests(); recovery_tests(); protocol_tests(); timeout_tests(); timing_waveform_tests(); encoder_tests();
    idle_bear_tests();
}
