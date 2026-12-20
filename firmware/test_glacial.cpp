#include "glacial.hpp"
#include <cassert>
#include <set>
#include <cstdio>
using namespace slolfo;
struct Color { uint8_t r,g,b; };

int main() {
    GlacialBoot boot;
    boot.start(100,true);
    assert(boot.tick(5000099,true)&&!boot.active);
    assert(boot.tick(5000100,true)&&boot.active);
    assert(boot.tick(5000110,false)&&!boot.tick(5100000,false));
    boot.start(200,true);
    assert(boot.tick(99000,false)&&!boot.tick(6000200,true)&&!boot.active);
    boot.start(300,false);
    assert(!boot.tick(6000300,true)&&!boot.active);

    assert(!glacial_long(0) && !glacial_long(glacial_one/2) && !glacial_long(glacial_one));
    assert(glacial_long(glacial_fallback));
    unsigned tries=0;
    assert(glacial_seed([&]{++tries;return uint32_t(0);})==glacial_fallback && tries==4);
    tries=0;
    assert(glacial_seed([&]{++tries;return glacial_fallback;})==glacial_fallback && tries==1);
    uint32_t rng=1527874357;
    for (unsigned n=0;n<260;++n) {
        const uint32_t seed=n<4 ? glacial_fallback+n : ((rng=rng*1664525u+1013904223u)&0x7fffffffu);
        std::set<uint32_t> seen;
        auto x=seed;
        bool distinct=true;
        for (unsigned i=0;i<=glacial_steps;++i) {
            if (!seen.insert(x).second) { distinct=false; break; }
            x=glacial_next(x);
        }
        assert(glacial_long(seed)==distinct);
    }

    GlacialClock c;
    const uint64_t t=100, p=60000000, maxp=165888000000000ULL;
    c.start(glacial_fallback,t,p);
    auto s=c.sample();
    auto a=s.live;
    auto b=s.target;
    assert(s.high && s.boundary==t && a.x==glacial_fallback && a.y==b.x);
    c.advance(t+p/2-1);
    assert(c.sample().high);
    c.advance(t+p/2);
    assert(!c.sample().high);
    c.advance(t+p-1);
    assert(!c.sample().high && c.sample().target.y==b.y);
    c.advance(t+p);
    s=c.sample();
    assert(s.live.x==b.x && s.live.y==b.y && s.high && s.boundary==t+p);
    c.advance(t+3*p+10000);
    auto seen=c.sample();
    for (unsigned i=0;i<3;++i) a={a.y,glacial_next(a.y)};
    assert(seen.source.x==a.x && seen.source.y==a.y && seen.boundary==t+3*p);
    auto d=glacial_duties(seen,true);
    c.retime(t+3*p+10000,maxp);
    assert(glacial_duties(c.sample(),true)==d);
    c.advance(c.last+maxp-c.elapsed);
    assert(c.sample().source.x==seen.target.x);
    GlacialSample rails{{0,glacial_one},{},{},0,false};
    auto bi=glacial_duties(rails,true), uni=glacial_duties(rails,false);
    assert(bi[0]==0 && bi[1]==4095 && bi[2]==0);
    assert(uni[0]==2048 && uni[1]==4095 && uni[2]==2048);
    assert(glacial_pixel({glacial_one,0},true)==63);
    assert(glacial_pixel({glacial_one,0},false)==31);

    GlacialDisplay<Color> v;
    auto pixels=[](const auto& f) { unsigned red=0; for (unsigned i=0;i<64;++i) if(f[i].r&&!f[i].g)red|=1u<<(i/8); return red; };
    GlacialSample dart{{0,0},{0,0},{glacial_one,glacial_one},t,true};
    auto frame=v.frame(dart,t,true);
    assert(frame[56].r==28 && !pixels(frame));
    frame=v.frame(dart,t+glacial_dart_us,true);
    assert(frame[7].r>0 && frame[7].g==0 && frame[56].r==28);
    dart.live={glacial_one,glacial_one};
    frame=v.frame(dart,t+glacial_dart_us+50000,true);
    assert(frame[56].b==24 && frame[7].g==28);
    frame=v.frame(dart,t+glacial_dart_us+50000+glacial_trail_us,true);
    assert(frame[56].b==0 && frame[7].g==28);
    GlacialSample shared{{21443,85771},{21443,85771},{85771,343070},t,true};
    frame=v.frame(shared,t+1000,false);
    assert(frame[24].r==28 && frame[24].g==0);
    frame=v.frame(shared,t+300000,false);
    assert(frame[24].g==28);
    std::puts("Glacial: boot/release, seed qualification, period changes, boundary/gate, PWM ranges, real-cell trail, dart, shared-cell blink passed");
}
