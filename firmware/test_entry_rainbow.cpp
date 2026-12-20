#include "entry_rainbow.hpp"
#include <cassert>
struct Color {uint8_t r,g,b;};
bool eq(Color a,Color b) { return a.r==b.r && a.g==b.g && a.b==b.b; }
int main() {
    assert(!slolfo::entry_rainbow_visible(false,100,100));
    assert(!slolfo::entry_rainbow_visible(true,99,100));
    assert(slolfo::entry_rainbow_visible(true,100,100));
    assert(slolfo::entry_rainbow_visible(true,1000099,100));
    assert(!slolfo::entry_rainbow_visible(true,1000100,100));
    const auto a=slolfo::entry_rainbow_frame<Color>(0), b=slolfo::entry_rainbow_frame<Color>(53000);
    assert(a[0].r==28 && a[0].g==0 && a[0].b==0);
    assert(!eq(a[0],a[1]) && !eq(a[0],a[8]) && !eq(a[0],b[0]));
    for (auto p:b) assert((p.r||p.g||p.b) && p.r<=28 && p.g<=28 && p.b<=28);
}
