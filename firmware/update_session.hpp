#pragma once
#include "update_layout.hpp"
#include <algorithm>
#include <limits>
namespace slofo_update {
constexpr char kVersion[]="2027.1.1.2";
constexpr uint32_t kBuild=2027010102;
struct Release {uint32_t size=0,address=0,abi=0;char target[32]{},hardware[32]{},version[24]{},sha256[65]{};};
inline bool version(const char*s,uint32_t (&v)[4]){
 if(!s||!*s)return false;
 for(unsigned i=0;i<4;++i){if(*s<'0'||*s>'9')return false;v[i]=0;do{unsigned d=*s++-'0';if(v[i]>(UINT32_MAX-d)/10)return false;v[i]=v[i]*10+d;}while(*s>='0'&&*s<='9');if(i<3){if(*s++!='.')return false;}else if(*s)return false;}return true;
}
inline bool eligible(const Release&r,uint8_t (&hash)[32]){
 if(!std::memchr(r.target,0,sizeof(r.target))||!std::memchr(r.hardware,0,sizeof(r.hardware))||!std::memchr(r.version,0,sizeof(r.version))||!std::memchr(r.sha256,0,sizeof(r.sha256)))return false;
 if(r.size<512||r.size>kMax||r.size%kSector||r.address!=0x10000000+kApp||r.abi!=1||std::strcmp(r.target,"slofo-rp2350-matrix")||std::strcmp(r.hardware,"waveshare-rp2350-matrix"))return false;
 uint32_t a[4],b[4];if(!version(r.version,a)||!version(kVersion,b))return false;
 for(unsigned i=0;i<4;++i){if(a[i]<b[i])return false;if(a[i]>b[i])break;}
 if(std::strlen(r.sha256)!=64)return false;
 for(unsigned i=0;i<32;++i){unsigned v=0;for(unsigned j=0;j<2;++j){char c=r.sha256[i*2+j];if(c>='0'&&c<='9')v=v*16+c-'0';else if(c>='a'&&c<='f')v=v*16+c-'a'+10;else return false;}hash[i]=v;}return true;
}
// Finish verification may outlive the old restart timer. Start at the actual
// commit completion; let USB service the queued reply before leaving.
struct RestartGrace {
 uint32_t deadline=0,drainedAt=0;bool armed=false,drained=false;
 void arm(uint32_t now){armed=true;drained=false;deadline=now+5000;}
 bool ready(uint32_t now,bool replyDrained){
  if(!armed)return false;
  if(replyDrained&&!drained){drained=true;drainedAt=now;}
  return (drained&&uint32_t(now-drainedAt)>=1000)||int32_t(now-deadline)>=0;
 }
};
// Flash and Digest are adapters; the same transaction code is exercised on host.
template<class Flash,class Digest> struct Session {
 bool active=false,committed=false;uint32_t length=0,offset=0,lastAt=0;uint8_t hash[32]{};char imageVersion[24]{};
 bool begin(const Release&r,uint32_t now){
  uint8_t candidate[32];if(active||committed||!eligible(r,candidate))return false;
  // The SDK erase call has no status result. Verify the physical sector
  // before accepting a chunk that could overwrite a previously committed stage.
  if(!Flash::erase(kMeta,kSector))return false;
  const auto* metadata=Flash::read(kMeta);
  if(!std::all_of(metadata,metadata+kSector,[](uint8_t b){return b==0xff;}))return false;
  // Erase each staging sector only when its first chunk arrives. This keeps
  // begin bounded and USB responsive even for maximum-sized future images.
  length=r.size;offset=0;lastAt=now;std::memcpy(hash,candidate,32);std::strcpy(imageVersion,r.version);active=true;return true;
 }
 bool chunk(uint32_t sequence,uint32_t at,const uint8_t*bytes,size_t n,uint32_t now){
  if(!active||committed||!bytes||at%256||at>length||n!=std::min<uint32_t>(256,length-at)||!n||sequence!=at/256)return false;
  if(at!=offset){if(at+n==offset&&!std::memcmp(Flash::read(kStage+at),bytes,n)){lastAt=now;return true;}return false;}
  if(at%4096==0&&!Flash::erase(kStage+at,4096))return false;
  alignas(4) uint8_t page[256];std::memset(page,255,sizeof(page));std::memcpy(page,bytes,n);
  if(!Flash::program(kStage+at,page,sizeof(page))||std::memcmp(Flash::read(kStage+at),page,sizeof(page)))return false;
  offset+=n;lastAt=now;return true;
 }
 bool finish(const char*claim,uint32_t now){
  if(!active||committed||offset!=length||!claim)return false;
  char expected[65];static const char h[]="0123456789abcdef";for(unsigned i=0;i<32;++i){expected[2*i]=h[hash[i]>>4];expected[2*i+1]=h[hash[i]&15];}expected[64]=0;
  uint8_t actual[32];const auto*stage=Flash::read(kStage);
  if(std::strcmp(claim,expected)||!Digest::sha256(stage,length,actual)||std::memcmp(hash,actual,32)||!vectors(stage,length)||!marker(stage,length,kAbi,sizeof(kAbi))||!marker(stage,length,imageVersion,std::strlen(imageVersion)+1))return false;
  Record r{};r.magic=kMagic;r.abi=1;r.size=length;r.imageCrc=crc(stage,length);std::memcpy(r.sha256,hash,32);std::strcpy(r.version,imageVersion);r.recordCrc=crc(reinterpret_cast<const uint8_t*>(&r),offsetof(Record,recordCrc));
  alignas(4) uint8_t page[256];std::memset(page,255,sizeof(page));std::memcpy(page,&r,sizeof(r));
  if(!Flash::program(kMeta,page,sizeof(page))||std::memcmp(Flash::read(kMeta),&r,sizeof(r)))return false;
  committed=true;lastAt=now;return true;
 }
 void abort(){if(!committed)active=false;}
 void expire(uint32_t now){if(active&&!committed&&uint32_t(now-lastAt)>120000)active=false;}
};
}
