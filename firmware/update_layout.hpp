#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace slofo_update {
// Physical storage starts after the loader; ROM maps the app to XIP_BASE.
constexpr uint32_t kRunBase=0x10000000;
constexpr uint32_t kApp=0x10000, kMax=0x1f0000, kStage=0x800000, kMeta=0xfee000;
constexpr uint32_t kReserved=0xff0000, kFlashSize=0x1000000;
constexpr uint32_t kSector=4096;
// RP2350 ROM rolls flash mappings in whole sectors, not image-byte units.
// An unaligned window silently leaves the application's last sector unmapped.
constexpr uint32_t launch_window(uint32_t size){return size>=512&&size<=kMax?((size+kSector-1)&~(kSector-1)):0;}
constexpr char kAbi[]="SLOFO-RP2350-MIDI-ABI1";
constexpr uint32_t kMagic=0x53465550;
struct Record {uint32_t magic,abi,size,imageCrc;uint8_t sha256[32];char version[24];uint32_t recordCrc;};
static_assert(kApp+kMax<=kStage && kStage+kMax<=kMeta && kMeta+4096<=kReserved);
static_assert(sizeof(Record)<=256);
inline uint32_t crc(const uint8_t*p,size_t n){uint32_t c=~0u;while(n--){c^=*p++;for(unsigned i=0;i<8;++i)c=(c>>1)^((0u-(c&1))&0xedb88320u);}return ~c;}
inline bool valid(const Record&r){return r.magic==kMagic && r.abi==1 && r.size>=512 && r.size<=kMax && r.version[0] && std::memchr(r.version,0,sizeof(r.version)) && r.recordCrc==crc(reinterpret_cast<const uint8_t*>(&r),offsetof(Record,recordCrc));}
inline bool vectors(const uint8_t*p,size_t n){if(n<512)return false;uint32_t sp,pc;std::memcpy(&sp,p,4);std::memcpy(&pc,p+4,4);return sp>=0x20000000 && sp<=0x20082000 && !(sp&7) && (pc&1) && pc>=kRunBase && pc<kRunBase+n;}
inline bool marker(const uint8_t*p,size_t n,const char*s,size_t len){if(!len ||len>n)return false;for(size_t i=0;i<=n-len;++i)if(!std::memcmp(p+i,s,len))return true;return false;}
inline bool image(const uint8_t*p,const Record&r){return crc(p,r.size)==r.imageCrc && vectors(p,r.size) && marker(p,r.size,kAbi,sizeof(kAbi)) && marker(p,r.size,r.version,std::strlen(r.version)+1);}
// Metadata is committed only after staging has been verified. Never modify the
// resident loader, metadata, staging image or final64KiB during active-image copy.
// A failed copy is retried from the unchanged stage at the next boot.
template<class Read,class Erase,class Program>
bool install(const Record&r,Read read,Erase erase,Program program,uint8_t*buffer){
 if(!valid(r))return false;
 if(image(read(kApp),r))return true;
 if(!image(read(kStage),r))return false;
 for(uint32_t off=0;off<r.size;off+=4096){uint32_t n=r.size-off;if(n>4096)n=4096;std::memset(buffer,255,4096);std::memcpy(buffer,read(kStage+off),n);if(!erase(kApp+off,4096)||!program(kApp+off,buffer,4096))return false;}
 return image(read(kApp),r);
}
}
