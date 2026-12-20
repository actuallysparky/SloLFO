#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace bear {
enum class Pose : uint8_t { Sleep, Peek, Offended, Drowsy, MuzzleDown, NoseDown };
enum class Breath : uint8_t { Muzzle, Nose, Light };
inline constexpr const char *art[] = {
    ".BB..BB." "BEEBBEEB" "BBBBBBBB" "B..BB..B" "BBBMMBBB" "BBM..MBB" ".BBMMBB." "..BBBB..",
    ".BB..BB." "BEEBBEEB" "BBBBBBBB" "B..BBW.B" "BBBMMBBB" "BBM..MBB" ".BBMMBB." "..BBBB..",
    ".BB..BB." "BEEBBEEB" "BBBBB..B" "B..BBW.B" "BBBMMBBB" "BBM..MBB" ".BBMMBB." "..BBBB..",
    ".BB..BB." "BEEBBEEB" "BBBBBBBB" "B..BBM.B" "BBBMMBBB" "BBM..MBB" ".BBMMBB." "..BBBB..",
    // Whole muzzle moves one row down, with its nose; head/ears/eyes stay fixed.
    ".BB..BB." "BEEBBEEB" "BBBBBBBB" "B..BB..B" "BBBBBBBB" "BBBMMBBB" ".BM..MB." "..BMMB..",
    // Alternative: muzzle stays fixed, just its two-cell nose drops one row.
    ".BB..BB." "BEEBBEEB" "BBBBBBBB" "B..BB..B" "BBBMMBBB" "BBMMMMBB" ".BB..BB." "..BBBB..",
};
struct Color { uint8_t r, g, b; };
using Frame = std::array<Color, 64>;
// Low electrical drive codes; do not call the emitted light 'brown'.
// Order per palette: B=head, E=ear, M=muzzle, W=eye.
inline constexpr Color palettes[3][4] = {
    {{10,2,0},{3,0,0},{14,4,1},{10,8,5}},   // darker, less green in head AND muzzle
    {{12,2,1},{3,0,0},{14,3,1},{10,7,4}},   // redder amber alternative
    {{8,8,7},{2,2,1},{14,14,11},{16,16,14}}, // neutral warm white
};
inline constexpr const char *palette_names[] = {"dark-amber", "red-amber", "neutral"};
inline constexpr uint16_t kFrameBudget = 960; // RGB-code sum; not measured current
inline constexpr uint8_t kChannelCap = 16;
// Exact RP2350-Matrix vendor WS2812_show(): R<<24 | G<<16 | B<<8.
// PIO shifts left and pulls after 24 bits, so these three bytes go R,G,B.
inline uint32_t led_word(Color c){return (uint32_t(c.r)<<24)|(uint32_t(c.g)<<16)|(uint32_t(c.b)<<8);}

struct Animation {
    uint64_t wake_at=0;
    bool awake=false;
    uint32_t wakes=0;
    void wake(uint64_t now) { wake_at=now; awake=true; ++wakes; }
    Pose pose(uint64_t now, Breath breath) {
        if (awake) {
            const auto age=now-wake_at;
            if (age < 250000) return Pose::Peek;
            if (age < 5000000) return Pose::Offended;
            if (age < 7000000) return Pose::Peek;
            if (age < 9000000) return Pose::Drowsy;
            awake=false;
        }
        // A slow 8-second breath: 3 seconds up, 3 down, 2 up. No tweening.
        const auto t=now%8000000;
        if (t>=3000000 && t<6000000) {
            if (breath==Breath::Muzzle) return Pose::MuzzleDown;
            if (breath==Breath::Nose) return Pose::NoseDown;
        }
        return Pose::Sleep;
    }
    float light(uint64_t now, Breath breath) const {
        if (awake || breath!=Breath::Light) return 1.f;
        return .7f+.3f*(1.f-std::cos(float(now%8000000)*6.2831853f/8000000.f))*.5f;
    }
};

inline Frame render(Pose pose, unsigned palette, unsigned brightness, float breath_light=1.f) {
    Frame f{};
    palette=std::min(palette,2u); brightness=std::min(brightness,2u);
    const float levels[]={.4f,.7f,1.f};
    const float level=levels[brightness]*std::clamp(breath_light,0.f,1.f);
    uint32_t total=0;
    for (unsigned i=0;i<64;++i) {
        const char ch=art[unsigned(pose)][i];
        const int n=ch=='B'?0:ch=='E'?1:ch=='M'?2:ch=='W'?3:-1;
        if (n<0) continue;
        const auto c=palettes[palette][n];
        f[i]={uint8_t(std::lround(c.r*level)),uint8_t(std::lround(c.g*level)),uint8_t(std::lround(c.b*level))};
        total+=f[i].r+f[i].g+f[i].b;
    }
    if (total>kFrameBudget) for (auto &c:f) {
        c.r=uint8_t(uint32_t(c.r)*kFrameBudget/total);
        c.g=uint8_t(uint32_t(c.g)*kFrameBudget/total);
        c.b=uint8_t(uint32_t(c.b)*kFrameBudget/total);
    }
    return f;
}
inline unsigned physical_index(unsigned x,unsigned y,unsigned rotation) {
    for(unsigned i=0;i<(rotation%4);++i){const auto oldx=x;x=7-y;y=oldx;}
    // Vendor coordinates are row then column, index=8*row+column, no zigzag.
    return y*8+x;
}

struct Vec { float x,y,z; };
inline float norm(Vec v){return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);}
// Bench-demo motion wake: latch an armed state after stillness, then accept a
// gentle tilt/move or a short impulse. Do not demand a return to the original
// gravity vector. Rearming requires cooldown AND fresh stillness.
enum class WakeReason : uint8_t { None, GentleMotion, Impulse };
inline constexpr const char *wake_reason_names[]={"none","gentle-motion","impulse"};
class MotionDetector {
    Vec baseline_{},smooth_{},impulse_direction_{};
    bool initialized_=false,armed_=false,tracking_candidate_=false;
    uint64_t started_=0,last_=0,quiet_since_=0,inhibit_until_=0,motion_us_=0,impulse_us_=0;
    float noise_=.002f;
    void disarm(uint64_t now,uint64_t delay){
        armed_=false;quiet_since_=0;motion_us_=impulse_us_=0;tracking_candidate_=false;
        inhibit_until_=now+delay;
    }
public:
    float threshold=.035f;
    float residual=0,motion=0;
    uint32_t rejected=0;
    uint32_t candidates=0;
    WakeReason reason=WakeReason::None;
    bool armed()const{return armed_;}
    bool candidate()const{return motion_us_ || impulse_us_;}
    uint64_t quiet_ms(uint64_t now)const{return quiet_since_ && now>=quiet_since_?(now-quiet_since_)/1000:0;}
    uint64_t cooldown_ms(uint64_t now)const{return now<inhibit_until_?(inhibit_until_-now)/1000:0;}
    float motion_threshold()const{return std::max(threshold,noise_*6.f);}
    float impulse_threshold()const{return std::max(.12f,threshold*4.f);}
    void reset(){*this=MotionDetector{};}
    void suppress(uint64_t now){disarm(now,12000000);}
    bool ready(uint64_t now)const{return initialized_ && now-started_>=2000000;}
    bool update(Vec a,uint64_t now){
        if(!std::isfinite(a.x)||!std::isfinite(a.y)||!std::isfinite(a.z)||norm(a)>7.f||norm(a)<.25f){
            disarm(now,1000000);++rejected;return false;
        }
        if(!initialized_){
            if(norm(a)<.5f||norm(a)>1.5f)return false;
            initialized_=true;baseline_=smooth_=a;started_=last_=now;quiet_since_=now;return false;
        }
        if(now<=last_){disarm(last_,1000000);++rejected;return false;}
        const auto elapsed=now-last_;last_=now;
        if(elapsed>100000){baseline_=smooth_=a;disarm(now,1000000);++rejected;return false;}
        const Vec delta{a.x-baseline_.x,a.y-baseline_.y,a.z-baseline_.z};
        residual=norm(delta);
        const float slow=float(elapsed)/(700000.f+float(elapsed));
        const float fast=float(elapsed)/(20000.f+float(elapsed));
        baseline_.x+=slow*delta.x;baseline_.y+=slow*delta.y;baseline_.z+=slow*delta.z;
        smooth_.x+=fast*(a.x-smooth_.x);smooth_.y+=fast*(a.y-smooth_.y);smooth_.z+=fast*(a.z-smooth_.z);
        motion=norm({smooth_.x-baseline_.x,smooth_.y-baseline_.y,smooth_.z-baseline_.z});
        const float quiet_level=std::clamp(threshold*.5f,.012f,.025f);
        const bool quiet=motion<quiet_level && residual<std::max(.08f,threshold*2.f);
        if(quiet){
            if(!quiet_since_)quiet_since_=now;
            const float n=float(elapsed)/(200000.f+float(elapsed));
            noise_+=n*(motion-noise_);
        }
        else quiet_since_=0;
        if(!ready(now)||now<inhibit_until_)return false;
        if(!armed_){
            if(quiet_ms(now)>=600)armed_=true;
            return false;
        }
        if(residual>2.f){disarm(now,1000000);++rejected;return false;}
        if(motion>=motion_threshold())motion_us_+=elapsed;
        else motion_us_=elapsed*2>=motion_us_?0:motion_us_-elapsed*2;
        if(residual>=impulse_threshold()){
            if(impulse_us_ && delta.x*impulse_direction_.x+delta.y*impulse_direction_.y+delta.z*impulse_direction_.z<=0)impulse_us_=0;
            impulse_direction_=delta;impulse_us_+=elapsed;
        }else impulse_us_=0;
        if(candidate()&&!tracking_candidate_){tracking_candidate_=true;++candidates;}
        if(!candidate())tracking_candidate_=false;
        if(motion_us_>=60000 || impulse_us_>=4000){
            reason=impulse_us_>=4000?WakeReason::Impulse:WakeReason::GentleMotion;
            suppress(now);return true;
        }
        return false;
    }
};
} // namespace bear
