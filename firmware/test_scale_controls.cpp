#include "scale_controls.hpp"
#include "state_journal.hpp"
#include "waveforms.hpp"
#include <cassert>
#include <iostream>
#include <vector>
using namespace slolfo;
constexpr uint64_t minute=60000000ULL,hour=60*minute,day=24*hour,month=30*day;
constexpr uint64_t mins[4]={minute,hour,day,month},maxs[4]={hour,day,64*day,64*month},steps[4]={minute,hour,day/2,month};
struct Color {uint8_t r=0,g=0,b=0;bool operator==(Color c)const{return r==c.r&&g==c.g&&b==c.b;}};
constexpr Color colors[4]={{4,19,25},{6,25,11},{25,16,3},{23,7,25}};
int main() {
    // Every canonical detent must undo exactly, including all three boundaries.
    struct Setting {uint64_t p;uint8_t u;};
    std::vector<Setting> settings{{minute,0}};
    uint64_t p=minute;uint8_t u=0;
    while(p<64*month) {const auto before=p;p=step_scale(p,1,u,mins,maxs,steps);assert(p>before);settings.push_back({p,u});assert(settings.size()<300);}
    assert(settings.size()==271);
    assert(step_scale(p,1,u,mins,maxs,steps)==64*month&&u==3);
    for(size_t i=settings.size()-1;i>0;--i) {p=step_scale(p,-1,u,mins,maxs,steps);assert(p==settings[i-1].p&&u==settings[i-1].u);}
    assert(step_scale(p,-1,u,mins,maxs,steps)==minute&&u==0);
    const uint64_t boundaries[3]={hour,day,64*day},dest[3]={2*hour,day+day/2,3*month};
    for(uint8_t i=0;i<3;++i) {u=i;assert(step_scale(boundaries[i],1,u,mins,maxs,steps)==dest[i]&&u==i+1);assert(step_scale(dest[i],-1,u,mins,maxs,steps)==boundaries[i]&&u==i);}
    // Tapped ranges overlap. Direction remains monotonic even off-grid/out of range.
    for(uint64_t period : {minute,59*minute,hour,2*hour,day,day+day/2,30*day,60*day,64*day,90*day,64*month}) {
        for(uint8_t unit=0;unit<4;++unit)for(int dir : {-1,1}) {
            uint8_t selected=unit;const auto next=step_scale(period,dir,selected,mins,maxs,steps);
            assert(next>=minute&&next<=64*month&&selected<4);
            assert(dir>0?next>=period:next<=period);
        }
    }
    u=3;assert(step_scale(month,-1,u,mins,maxs,steps)==month-day/2&&u==2);
    u=1;assert(step_scale(hour,-1,u,mins,maxs,steps)==59*minute&&u==0);
    // Retime at each boundary: the exact phase and every CV duty stay continuous.
    for(int i=0;i<3;++i)for(int dir : {-1,1}) {
        State old{dir>0?boundaries[i]:dest[i],0x31415926,true,uint8_t(dir>0?i:i+1)};
        const uint64_t anchor=12345,now=987654321;
        const uint32_t phase=phase_at(old,anchor,now);State changed=old;changed.phase_q32=phase;
        changed.period_us=step_scale(old.period_us,dir,changed.selected_unit,mins,maxs,steps);
        assert(phase_at(changed,now,now)==phase);
        assert(duties(phase_at(changed,now,now),true)==duties(phase,true));
    }
    // Endpoint frames preserve existing pie / fractional reading-order semantics.
    auto pie=period_frame(1,2*hour,colors[1],maxs,steps);int lit=0;for(auto c:pie)if(c.g)++lit;assert(lit==6);
    auto half=period_frame(2,day+day/2,colors[2],maxs,steps);assert(half[0]==colors[2]);assert(half[1]==scale_dim(colors[2],.5));assert(half[2]==Color{});
    for(uint8_t i=0;i<3;++i)for(int dir : {-1,1}) {
        uint8_t old=dir>0?i:i+1,next=dir>0?i+1:i;
        auto from=period_frame(old,dir>0?boundaries[i]:dest[i],colors[old],maxs,steps);
        auto to=period_frame(next,dir>0?dest[i]:boundaries[i],colors[next],maxs,steps);
        ScaleTransition<Color> wipe;wipe.begin(from,old,dir,colors[next],1000);
        assert(wipe.active(1000)&&wipe.frame(to,1000)==from);
        assert(!wipe.active(321000)&&wipe.frame(to,321000)==to);
        for(uint64_t t=21000;t<321000;t+=20000) {assert(wipe.active(t));auto frame=wipe.frame(to,t);assert(frame.size()==64);}
        if(old>=2) {auto quarter=wipe.frame(to,81000);int untouched_row=dir>0?7:0;for(int x=0;x<8;++x)assert(quarter[untouched_row*8+x]==from[untouched_row*8+x]);}
        // Rapid reverse starts at the visible in-flight frame, not a stale endpoint.
        auto visible=wipe.frame(to,81000);wipe.begin(visible,next,-dir,colors[old],81000);assert(wipe.frame(from,81000)==visible);
        wipe.cancel();assert(!wipe.active(81000)&&wipe.frame(to,81000)==to);
    }
    // The wipe really follows the outgoing geometry, including a change of unit.
    std::array<Color,64> old_full{},new_full{};old_full.fill(colors[0]);new_full.fill(colors[1]);
    for(uint8_t old : {uint8_t(0),uint8_t(1)}) {
        ScaleTransition<Color> clockwise;clockwise.begin(old_full,old,1,colors[1],1000);
        auto quarter=clockwise.frame(new_full,81000);assert(quarter[7]==colors[1]&&quarter[56]==colors[0]);
        ScaleTransition<Color> counter;counter.begin(old_full,old,-1,colors[1],1000);
        quarter=counter.frame(new_full,81000);assert(quarter[0]==colors[1]&&quarter[63]==colors[0]);
    }
    for(uint8_t old : {uint8_t(2),uint8_t(3)}) {
        ScaleTransition<Color> down;down.begin(old_full,old,1,colors[1],1000);
        auto quarter=down.frame(new_full,81000);assert(quarter[0]==colors[1]&&quarter[63]==colors[0]);
        ScaleTransition<Color> up;up.begin(old_full,old,-1,colors[1],1000);
        quarter=up.frame(new_full,81000);assert(quarter[56]==colors[1]&&quarter[0]==colors[0]);
    }
    std::cout<<"270 detents reversible, manual-range direction, phase/CV continuity and 320ms outgoing-scale wipes passed\n";
}
