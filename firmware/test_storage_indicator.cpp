#include "storage_indicator.hpp"
#include <cassert>
#include <cstdio>
using slolfo::BootResult;
struct Color { uint8_t r,g,b; };
bool equals(Color a,Color b) { return a.r==b.r&&a.g==b.g&&a.b==b.b; }
int main() {
    const Color base{2,4,18}, amber{28,12,0}, half_amber{15,8,9}, red{28,0,0},
        magenta{28,0,28}, half_magenta{15,2,23};
    auto at=[base](bool fault,BootResult mode,uint64_t t) {return slolfo::storage_indicator(base,fault,mode,t);};
    for (const auto m:{BootResult::Recovered,BootResult::Corrupt}) {
        const bool a=m==BootResult::Recovered;
        for (const uint64_t t:{0ULL,6'999'999ULL,7'000'000ULL})
            assert(equals(at(false,m,t),a?amber:magenta));
        assert(equals(at(false,m,8'500'000),a?half_amber:half_magenta));
        assert(equals(at(false,m,10'000'000),base));
        assert(equals(at(false,m,1'000'000'000),base));
    }
    for (auto m:{BootResult::Empty,BootResult::Restored,BootResult::Recovered,BootResult::Corrupt,BootResult::IoError})
        for (const uint64_t t:{0ULL,7'000'000ULL,8'500'000ULL,10'000'000ULL,1'000'000'000ULL})
            assert(equals(at(true,m,t),red));
    assert(equals(at(false,BootResult::Restored,0),base));
    assert(equals(at(false,BootResult::Empty,8'500'000),base));
    std::puts("Amber and magenta start fading at 7 s, clear at 10 s; red overrides and persists.");
}
