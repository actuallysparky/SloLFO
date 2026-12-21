#pragma once
#include <cstddef>
#include <cstdint>
#include <initializer_list>
namespace slofo_wire {
constexpr size_t kMaxJson=4096,kMaxWire=4690;
// Incremental packed SysEx decoder; real-time bytes may interleave without cancelling it.
class Decoder {
  size_t prefix_=0,size_=0; uint8_t high_=0,group_=0;bool active_=false;
  uint32_t started_=0;
 public:
  char json[kMaxJson+1]={};uint32_t rejected=0;
  void reset(){prefix_=size_=group_=0;active_=false;}
  void expire(uint32_t now){if(active_&&uint32_t(now-started_)>1000){++rejected;reset();}}
  bool feed(uint8_t v,uint32_t now){
    expire(now);
    if(v>=0xf8)return false;
    if(v==0xf0){reset();active_=true;started_=now;return false;}
    if(!active_)return false;
    if(v==0xf7){bool ok=prefix_==4&&size_>0&&group_!=1;json[size_]=0;reset();if(!ok)++rejected;return ok;}
    if(v&0x80){++rejected;reset();return false;}
    static constexpr uint8_t prefix[]={0x7d,0x42,0x41,1};
    if(prefix_<4){if(v!=prefix[prefix_++]){++rejected;reset();}return false;}
    if(group_==0){high_=v;group_=1;return false;}
    if(size_>=kMaxJson){++rejected;reset();return false;}
    json[size_++]=static_cast<char>(v|(((high_>>(group_-1))&1)<<7));
    if(++group_==8)group_=0;
    return false;
  }
};
inline size_t encode(const char*json,size_t n,uint8_t*out,size_t cap){
  if(n==0||n>kMaxJson||cap<6+n+(n+6)/7)return 0;
  size_t w=0;for(uint8_t v:{uint8_t(0xf0),uint8_t(0x7d),uint8_t(0x42),uint8_t(0x41),uint8_t(1)})out[w++]=v;
  for(size_t i=0;i<n;i+=7){size_t h=w++;out[h]=0;for(size_t j=0;j<7&&i+j<n;++j){uint8_t v=static_cast<uint8_t>(json[i+j]);out[h]|=(v>>7)<<j;out[w++]=v&127;}}
  out[w++]=0xf7;return w;
}

}
