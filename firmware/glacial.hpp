#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace slolfo {
constexpr uint32_t glacial_one=0x80000000u;
constexpr uint32_t glacial_fallback=493921239u;
constexpr unsigned glacial_steps=1024;
constexpr uint64_t glacial_hold_us=5000000;
constexpr uint64_t glacial_dart_us=450000;
constexpr uint64_t glacial_trail_us=3000000;

constexpr uint32_t glacial_next(uint32_t x) {
    return uint32_t((uint64_t(x)*(glacial_one-x))>>29);
}
inline bool glacial_long(uint32_t seed) {
    if (seed==0 || seed>=glacial_one) return false;
    uint32_t slow=seed, fast=seed;
    for (unsigned i=1;i<=glacial_steps;++i) {
        slow=glacial_next(slow);
        fast=glacial_next(glacial_next(fast));
        if (slow!=fast) continue;
        unsigned tail=0, cycle=1;
        slow=seed;
        while (slow!=fast) { slow=glacial_next(slow); fast=glacial_next(fast); ++tail; }
        for (fast=glacial_next(slow); fast!=slow; fast=glacial_next(fast)) ++cycle;
        return tail+cycle>glacial_steps;
    }
    return true;
}
template<class Random> uint32_t glacial_seed(Random draw) {
    for (unsigned i=0;i<4;++i) {
        const uint32_t seed=draw()&(glacial_one-1);
        if (glacial_long(seed)) return seed;
    }
    return glacial_fallback;
}

struct GlacialBoot {
    uint64_t began=0;
    bool suppress=false, active=false;
    void start(uint64_t now,bool down) { began=now; suppress=down; active=false; }
    bool tick(uint64_t now,bool down) {
        if (!suppress) return false;
        if (!down) suppress=false;
        else if (now-began>=glacial_hold_us) active=true;
        return true;
    }
};

struct GlacialPoint { uint32_t x, y; };
struct GlacialSample {
    GlacialPoint live, source, target;
    uint64_t boundary;
    bool high;
};

struct GlacialClock {
    uint32_t x=0, y=0, z=0;
    uint64_t last=0, elapsed=0, period=1, boundary=0;
    void start(uint32_t seed,uint64_t now,uint64_t interval) {
        x=seed; y=glacial_next(x); z=glacial_next(y);
        last=boundary=now; elapsed=0; period=interval;
    }
    void advance(uint64_t now) {
        if (now<last) return;
        uint64_t delta=now-last;
        last=now;
        // Split quotient and remainder so lifetime-sized deltas never overflow.
        uint64_t wraps=delta/period;
        elapsed+=delta%period;
        if (elapsed>=period) { elapsed-=period; ++wraps; }
        if (!wraps) return;
        boundary=now-elapsed;
        // The on-device loop samples at 100 Hz with a minimum 60 s period.
        // Still account for any full periods skipped by a late service.
        while (wraps--) { x=y; y=z; z=glacial_next(z); }
    }
    void retime(uint64_t now,uint64_t interval) {
        advance(now);
        elapsed=std::min(interval-1, uint64_t(double(elapsed)/double(period)*double(interval)));
        period=interval;
    }
    GlacialSample sample() const {
        const double phase=double(elapsed)/double(period);
        const auto mix=[phase](uint32_t a,uint32_t b) {
            return uint32_t(std::llround(double(a)+(double(b)-double(a))*phase));
        };
        return {{mix(x,y),mix(y,z)},{x,y},{y,z},boundary,elapsed<(period+1)/2};
    }
};
inline std::array<uint16_t,3> glacial_duties(const GlacialSample& s,bool bipolar) {
    const auto duty=[bipolar](uint32_t x) {
        const uint64_t v=(bipolar?uint64_t(x):uint64_t(glacial_one)+x)*4095;
        return uint16_t(bipolar?(v+(uint64_t(1)<<30))>>31:(v+(uint64_t(1)<<31))>>32);
    };
    return {duty(s.live.x),duty(s.live.y),duty(s.high?glacial_one:0)};
}
inline unsigned glacial_pixel(GlacialPoint p,bool bipolar) {
    const unsigned rows=bipolar?8:4;
    const unsigned col=unsigned((uint64_t(p.x)*8)>>31);
    const unsigned row=unsigned((uint64_t(p.y)*rows)>>31);
    return 8*(rows-1-std::min(rows-1,row))+std::min(7u,col);
}
template<class Color> struct GlacialDisplay {
    std::array<uint64_t,64> departed{};
    unsigned previous=64;
    bool bipolar_last=false;
    std::array<Color,64> frame(const GlacialSample& s,uint64_t now,bool bipolar) {
        std::array<Color,64> out{};
        if (bipolar_last!=bipolar) {
            departed.fill(0); previous=64; bipolar_last=bipolar;
        }
        const auto live=glacial_pixel(s.live,bipolar);
        if (previous<64 && previous!=live) departed[previous]=now;
        previous=live;
        for (unsigned i=0;i<64;++i) {
            if (departed[i] && now-departed[i]<glacial_trail_us) {
                const auto f=glacial_trail_us-(now-departed[i]);
                out[i]={uint8_t(4*f/glacial_trail_us),uint8_t(14*f/glacial_trail_us),uint8_t(24*f/glacial_trail_us)};
            }
        }
        const uint64_t age=now>=s.boundary?now-s.boundary:0;
        const auto home=glacial_pixel(s.target,bipolar);
        const auto from=glacial_pixel(s.source,bipolar);
        unsigned dart=home;
        if (age<glacial_dart_us && from!=home) {
            const double t=double(age)/glacial_dart_us;
            const double eased=1.0-(1.0-t)*(1.0-t)*(1.0-t);
            const int px=int(from%8),py=int(from/8);
            dart=unsigned(std::lround(px+(int(home%8)-px)*eased))+
                8*unsigned(std::lround(py+(int(home/8)-py)*eased));
        }
        // The lower-right fault pixel stays distinguishable: a normal target pulses.
        const auto ping=uint8_t(10+((age/180000)%4==0?13:0));
        if (dart!=live) out[dart]={ping,0,0};
        out[live]=(from==home && home==live && age<220000)?
            Color{28,0,0}:Color{28,28,28};
        return out;
    }
};
} // namespace slolfo
