#include "update_layout.hpp"
#include <cassert>
#include <vector>
#include <iostream>
namespace u=slofo_update;
int main(){
 // RP2350 A2 ROM maps floor(window_size/4096) sectors when rolling XIP.
 // The failed field image was87352bytes: a word-rounded window loses its
 // final1336bytes (including initialized RAM data), so main is never reached.
 constexpr uint32_t failed_size=87352;
 static_assert(((failed_size+3u)&~3u)/u::kSector*u::kSector<failed_size);
 static_assert(u::launch_window(failed_size)==90112);
 for(uint32_t n:{512u,4095u,4096u,4097u,failed_size,u::kMax-1,u::kMax}){
  const auto window=u::launch_window(n);
  assert(window%u::kSector==0&&window>=n&&window<=u::kMax);
  assert(window-n<u::kSector);
 }
 for(uint32_t n:{0u,511u,u::kMax+1,UINT32_MAX})assert(!u::launch_window(n));
 std::vector<uint8_t> original(u::kFlashSize,255);u::Record r{};r.magic=u::kMagic;r.abi=1;r.size=8193;std::strcpy(r.version,"2026.12.20.1");
 auto*stage=original.data()+u::kStage;uint32_t sp=0x20082000,pc=u::kRunBase+513;std::memcpy(stage,&sp,4);std::memcpy(stage+4,&pc,4);std::memcpy(stage+512,u::kAbi,sizeof(u::kAbi));std::memcpy(stage+600,r.version,sizeof(r.version));
 r.imageCrc=u::crc(stage,r.size);r.recordCrc=u::crc(reinterpret_cast<const uint8_t*>(&r),offsetof(u::Record,recordCrc));assert(u::valid(r));assert(u::vectors(stage,r.size));
 uint8_t buf[4096];
 for(int failure=0;failure<6;++failure){auto flash=original;int operations=0;auto read=[&](uint32_t o){return flash.data()+o;};auto erase=[&](uint32_t o,size_t n){assert(o>=u::kApp&&o+n<=u::kApp+u::kMax);if(operations++==failure){std::memset(flash.data()+o,255,n/2);return false;}std::memset(flash.data()+o,255,n);return true;};auto program=[&](uint32_t o,const uint8_t*p,size_t n){assert(o>=u::kApp&&o+n<=u::kApp+u::kMax);if(operations++==failure){std::memcpy(flash.data()+o,p,n/2);return false;}std::memcpy(flash.data()+o,p,n);return true;};assert(!u::install(r,read,erase,program,buf));operations=100;assert(u::install(r,read,erase,program,buf));assert(u::image(read(u::kApp),r));int previous=operations;assert(u::install(r,read,erase,program,buf)&&operations==previous);assert(!std::memcmp(read(u::kStage),original.data()+u::kStage,u::kMax));assert(!std::memcmp(read(0),original.data(),u::kApp));assert(!std::memcmp(read(u::kMeta),original.data()+u::kMeta,u::kFlashSize-u::kMeta));}
 auto flash=original;flash[u::kStage+700]^=1;int mutations=0;assert(!u::install(r,[&](uint32_t o){return flash.data()+o;},[&](uint32_t,size_t){++mutations;return true;},[&](uint32_t,const uint8_t*,size_t){++mutations;return true;},buf));assert(!mutations);
 for(size_t i=0;i<sizeof(r);++i){auto bad=r;reinterpret_cast<uint8_t*>(&bad)[i]^=1;assert(!u::valid(bad));}
 auto bad=r;bad.size=u::kMax+1;bad.recordCrc=u::crc(reinterpret_cast<const uint8_t*>(&bad),offsetof(u::Record,recordCrc));assert(!u::valid(bad));bad=r;bad.size=511;bad.recordCrc=u::crc(reinterpret_cast<const uint8_t*>(&bad),offsetof(u::Record,recordCrc));assert(!u::valid(bad));
 uint32_t wrong=0x0fffffff;std::memcpy(stage+4,&wrong,4);assert(!u::vectors(stage,r.size));
 std::puts("SloFo update loader: bounds, corrupt metadata/stage, partial erase/program and idempotent reboot recovery passed");
}
