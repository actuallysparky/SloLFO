#pragma once
#include <cstddef>
#include <cstdint>
#include "bear.hpp"

namespace bear {
// Bus.read/write return false on timeout/NACK and own a <=2 ms transaction budget.
// No bus scan, FIFO, fusion library, external magnetometer, gyro or IRQ required.
template<class Bus> class Qmi8658 {
    Bus &bus_;
    unsigned step_=0,failures_=0;
    uint64_t next_=0,last_sample_=0;
    bool ready_=false;
public:
    uint8_t address=0x6a,who=0,revision=0;
    int16_t raw[3]{};
    uint32_t samples=0,errors=0;
    explicit Qmi8658(Bus&bus):bus_(bus){}
    bool ready()const{return ready_;}
    void fault(uint64_t now){ready_=false;step_=0;next_=now+2000000;++errors;}
    void service(uint64_t now){
        if(ready_ || now<next_)return;
        next_=now+2000;
        static constexpr uint8_t regs[]={0x08,0x02,0x03,0x06,0x08};
        static constexpr uint8_t vals[]={0x00,0x40,0x14,0x00,0x01}; // ±4g,500Hz
        if(step_<2){
            address=step_?0x6b:0x6a;
            uint8_t id=0;
            if(bus_.read(address,0,&id,1)&&id==5){who=id;step_=2;}
            else if(++step_==2)fault(now);
        }else if(step_==2){
            if(!bus_.read(address,1,&revision,1)){fault(now);return;}
            ++step_;
        }else if(step_>=3 && step_<8){
            if(!bus_.write(address,regs[step_-3],vals[step_-3])){fault(now);return;}
            ++step_;
        }else{
            // Verify configured accel-only operation, address increment and range/rate.
            uint8_t ctl[7]{};
            if(!bus_.read(address,2,ctl,7)||ctl[0]!=0x40||ctl[1]!=0x14||ctl[4]!=0||ctl[6]!=1){fault(now);return;}
            ready_=true;last_sample_=now;failures_=0;
        }
    }
    bool sample(uint64_t now,Vec &out){
        if(!ready_)return false;
        uint8_t status=0,data[6]{};
        if(!bus_.read(address,0x2e,&status,1)){
            if(++failures_>=3)fault(now);
            return false;
        }
        if(!(status&1)){if(now-last_sample_>300000)fault(now);return false;}
        if(!bus_.read(address,0x35,data,6)){if(++failures_>=3)fault(now);return false;}
        auto axis=[&](unsigned i){raw[i/2]=int16_t(uint16_t(data[i])|(uint16_t(data[i+1])<<8));return float(raw[i/2])/8192.f;};
        out={axis(0),axis(2),axis(4)};last_sample_=now;failures_=0;++samples;return true;
    }
};
} // namespace bear
