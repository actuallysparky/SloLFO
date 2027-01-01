#include "state_journal.hpp"
#include "fram_self_test_display.hpp"
#include "storage_indicator.hpp"
#include <cassert>
#include <cstdio>
using namespace slolfo;
struct Memory {
    std::array<uint8_t, FRAM_BYTES> bytes{};
    int remaining=-1, count=0;
    bool ignore_write=false, corrupt_body_read=false;
    bool step() { if(remaining==0)return false; if(remaining>0)--remaining; ++count; return true; }
    bool read(size_t a,uint8_t*p,size_t n) {
        assert(a+n<=bytes.size());
        for(size_t i=0;i<n;++i){if(!step())return false;p[i]=bytes[a+i];}
        if(corrupt_body_read&&n>4)p[60]^=1;
        return true;
    }
    bool write(size_t a,const uint8_t*p,size_t n) {
        assert(a+n<=bytes.size());
        for(size_t i=0;i<n;++i){if(!step())return false;if(!ignore_write)bytes[a+i]=p[i];}return true;
    }
};
bool same(State a,State b){return a.period_us==b.period_us&&a.phase_q32==b.phase_q32&&a.bipolar==b.bipolar&&a.selected_unit==b.selected_unit;}
struct Color {uint8_t r,g,b;};
int main(){
    constexpr auto v="2026.12.28.1";
    const State saved{PERIOD_MAX_US,0x12345678,false,3};
    Memory baseline;
    for(size_t slot=0;slot<SLOT_COUNT;++slot){auto r=encode(saved,slot+1);std::copy(r.begin(),r.end(),baseline.bytes.begin()+slot*SLOT_BYTES);}
    State out;
    auto good=baseline;Journal<Memory> j(good);
    assert(j.scan(out)==BootResult::Restored&&same(out,saved));
    good.count=0;assert(j.test_firmware(out,v)==FramSelfTest::Passed);assert(good.count==1544);
    const auto pattern=good.bytes;
    for(size_t i=60;i<CRC_OFFSET;++i)assert(pattern[i]==(i&1?0xaa:0x55));
    for(int n=0;n<70;++n)assert(j.append(saved));
    Journal<Memory> reboot(good);assert(reboot.scan(out)==BootResult::Restored&&same(out,saved));
    good.count=0;assert(reboot.test_firmware(out,v)==FramSelfTest::Skipped&&good.count==0);
    assert(reboot.test_firmware(out,"2026.12.28.2")==FramSelfTest::Passed);
    assert(reboot.test_firmware(out,nullptr)==FramSelfTest::Failed);
    assert(reboot.test_firmware(out,"")==FramSelfTest::Failed);
    assert(reboot.test_firmware(out,"123456789012345678901234")==FramSelfTest::Failed);
    // Every transfer-byte interruption across both records: retain settings,
    // latch failure for this boot, and never certify an unverified test write.
    for(int cut=0;cut<=1544;++cut){
        auto m=baseline;Journal<Memory> writing(m);assert(writing.scan(out)==BootResult::Restored);
        m.remaining=cut;const auto result=writing.test_firmware(out,v);
        assert(result==(cut==1544?FramSelfTest::Passed:FramSelfTest::Failed));
        if(cut<1544)assert(!writing.append(saved));
        m.remaining=-1;Journal<Memory> retry(m);const auto boot=retry.scan(out);
        assert((boot==BootResult::Restored||boot==BootResult::Recovered)&&same(out,saved));
        m.count=0;const auto test=retry.test_firmware(out,v);
        // Receipt commit completes at 772+516. A lost final readback may
        // report failure, but only after the first patterned test has passed.
        assert(test==(cut>=1288?FramSelfTest::Skipped:FramSelfTest::Passed));
        assert(m.count==(cut>=1288?0:1544));
    }
    Memory bad=baseline;Journal<Memory> failed(bad);failed.scan(out);
    bad.ignore_write=true;assert(failed.test_firmware(out,v)==FramSelfTest::Failed);
    bad.ignore_write=false;assert(failed.test_firmware(out,v)==FramSelfTest::Failed);
    Memory mismatch=baseline;Journal<Memory> mismatch_journal(mismatch);mismatch_journal.scan(out);
    mismatch.corrupt_body_read=true;assert(mismatch_journal.test_firmware(out,v)==FramSelfTest::Failed);
    mismatch.corrupt_body_read=false;assert(!mismatch_journal.append(saved));
    Memory blank;Journal<Memory> fresh(blank);assert(fresh.scan(out)==BootResult::Empty);
    assert(fresh.test_firmware(out,v)==FramSelfTest::Passed);
    Memory unreadable;unreadable.remaining=0;Journal<Memory> no_read(unreadable);
    assert(no_read.scan(out)==BootResult::IoError&&no_read.test_firmware(out,v)==FramSelfTest::Failed);
    // A malformed receipt never suppresses testing even with a valid record CRC.
    auto malformed=encode(saved,1);put(malformed.data()+32,TEST_STAMP_MAGIC,4);
    std::fill_n(malformed.begin()+36,24,uint8_t('x'));
    put(malformed.data()+CRC_OFFSET,crc32(malformed.data(),CRC_OFFSET),4);
    Memory invalid;std::copy(malformed.begin(),malformed.end(),invalid.bytes.begin());
    Journal<Memory> untested(invalid);assert(untested.scan(out)==BootResult::Restored);
    assert(untested.test_firmware(out,v)==FramSelfTest::Passed);
    std::array<Color,64> frame;frame.fill({1,2,3});
    assert(fram_self_test_check(frame,true,false,0));
    unsigned green=0;for(auto c:frame){assert(c.r==0&&c.b==0&&(c.g==0||c.g==28));green+=c.g!=0;}assert(green>=14);
    assert(fram_self_test_check(frame,true,false,2'999'999));
    // Control feedback must remain readable throughout the first-boot check.
    for (uint64_t age : {600000ULL, 2100000ULL, 2999999ULL, 3000000ULL}) {
        for (bool bipolar : {false, true}) {
            frame.fill({2, 8, 25});
            if (bipolar) std::fill(frame.begin() + 32, frame.end(), Color{25, 2, 2});
            else std::fill(frame.begin() + 32, frame.end(), Color{0, 0, 0});
            assert(!fram_self_test_check(frame, true, false, age, true));
            assert(frame[0].b == 25 && frame[32].r == (bipolar ? 25 : 0));
            frame[63] = storage_indicator(frame[63], true, BootResult::Restored, age);
            assert(frame[63].r == 28 && frame[63].g == 0 && frame[63].b == 0);
        }
    }
    for(bool fault:{false,true})for(uint64_t age:{0ULL,3'000'000ULL,86400'000'000ULL}){
        frame.fill({1,2,3});
        assert(fram_self_test_check(frame,true,fault,age)==(!fault&&age<3'000'000));
        if(fault){auto c=storage_indicator(frame[63],true,BootResult::Restored,age);assert(c.r==28&&c.g==0&&c.b==0);}
    }
    frame.fill({1,2,3});assert(!fram_self_test_check(frame,false,false,0)&&frame[0].r==1);
    std::puts("FRAM version receipt, 1545 power-cut boundaries, write/read failures and three-second check passed.");
}
