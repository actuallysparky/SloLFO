#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
namespace slolfo {
// A tap selects a stepping unit without changing time. Every subsequent turn
// must move time in its physical direction, including overlapping manual ranges.
inline uint64_t step_scale(uint64_t period, int direction, uint8_t &unit,
                           const uint64_t (&minimum)[4], const uint64_t (&maximum)[4],
                           const uint64_t (&step)[4]) {
    period = std::clamp(period, minimum[0], maximum[3]);
    unit = std::min<uint8_t>(unit, 3);
    if (!direction) return period;
    if (direction > 0) {
        if (period < minimum[unit]) return minimum[unit];
        if (period < maximum[unit]) return std::min(maximum[unit], period + step[unit]);
        while (unit < 3 && period >= maximum[unit]) ++unit;
        if (period >= maximum[3]) return maximum[3];
        return std::clamp((period / step[unit] + 1) * step[unit], minimum[unit], maximum[unit]);
    }
    if (period > maximum[unit]) return maximum[unit];
    if (unit && (period <= minimum[unit] || period - std::min(period, step[unit]) <= maximum[unit - 1])) {
        --unit;
        while (unit && period <= minimum[unit]) --unit;
        const uint64_t ceiling = std::min(maximum[unit], period - 1);
        return std::clamp(ceiling / step[unit] * step[unit], minimum[unit], maximum[unit]);
    }
    return std::max(minimum[unit], period - std::min(period, step[unit]));
}

inline const std::array<int,64> &period_pie_order() {
    static const auto order = [] {
        std::array<int,64> out{};
        for (int i=0;i<64;++i) out[i]=i;
        auto angle=[](int i) {double a=std::atan2(double(i%8)-3.5,3.5-double(i/8));return a<0?a+6.283185307179586:a;};
        std::sort(out.begin(),out.end(),[&](int a,int b) {
            const double aa=angle(a),bb=angle(b);
            return aa!=bb?aa<bb:std::hypot(a%8-3.5,a/8-3.5)<std::hypot(b%8-3.5,b/8-3.5);
        });
        return out;
    }();
    return order;
}
template<class Color> Color scale_dim(Color c,double amount) {
    amount=std::clamp(amount,0.0,1.0);
    return {static_cast<uint8_t>(std::lround(c.r*amount)),static_cast<uint8_t>(std::lround(c.g*amount)),static_cast<uint8_t>(std::lround(c.b*amount))};
}
template<class Color>
std::array<Color,64> period_frame(uint8_t unit,uint64_t period,Color color,
                                 const uint64_t (&maximum)[4],const uint64_t (&step)[4]) {
    std::array<Color,64> frame{};
    const double fill=unit>=2?double(period)/double(unit==2?2*step[2]:step[3]):std::min(1.0,double(period)/double(maximum[unit]))*64;
    for(int n=0;n<64;++n) frame[unit>=2?n:period_pie_order()[n]]=scale_dim(color,fill-n);
    return frame;
}

template<class Color> struct ScaleTransition {
    static constexpr uint64_t duration_us=320000;
    std::array<Color,64> previous{};
    uint64_t started=0;
    uint8_t outgoing=0;
    int direction=1;
    Color incoming{};
    bool running=false;
    bool active(uint64_t now) const {return running&&now>=started&&now-started<duration_us;}
    void cancel() {running=false;}
    void begin(const std::array<Color,64> &from,uint8_t unit,int dir,Color color,uint64_t now) {
        previous=from;outgoing=unit;direction=dir;incoming=color;started=now;running=true;
    }
    std::array<Color,64> frame(const std::array<Color,64> &target,uint64_t now) const {
        if(!active(now)) return target;
        const uint32_t progress=uint32_t((now-started)*65536/duration_us);
        if(!progress) return previous;
        // Cached geometry: no per-frame trigonometry and no sleeps or waits.
        static const auto angles=[] {
            std::array<uint32_t,64> a{};
            for(int i=0;i<64;++i) {
                double v=std::atan2(double(i%8)-3.5,3.5-double(i/8));
                if(v<0)v+=6.283185307179586;
                a[i]=uint32_t(v*65536/6.283185307179586);
            }
            return a;
        }();
        auto result=previous;
        const Color edge=scale_dim(incoming,0.65);
        for(int i=0;i<64;++i) {
            bool passed,seam;
            if(outgoing<2) {
                const int32_t angle=int32_t(direction>0?angles[i]:(65536-angles[i])%65536);
                passed=angle<int32_t(progress);
                const int32_t distance=angle-int32_t(progress);
                seam=distance>-2400&&distance<2400;
            } else {
                const uint32_t row=uint32_t(direction>0?i/8:7-i/8);
                passed=(2*row+1)*65536<progress*16;
                seam=row==std::min<uint32_t>(7,progress*8/65536);
            }
            result[i]=seam?edge:passed?target[i]:previous[i];
        }
        return result;
    }
};
} // namespace slolfo
