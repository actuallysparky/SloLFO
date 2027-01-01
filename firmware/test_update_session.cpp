#include "update_session.hpp"
#include "update_wire.hpp"
#include <array>
#include <vector>
#include <cassert>
#include <cstdio>
namespace u=slofo_update;
static std::vector<uint8_t> flash(u::kFlashSize,255),reference(4096,0x42);
struct Flash {static int writes,fail;
 static inline size_t metadata_erase_bytes=u::kSector;
 static const uint8_t*read(uint32_t at){return flash.data()+at;}
 static bool erase(uint32_t at,size_t n){assert((at==u::kMeta||(at>=u::kStage&&at+n<=u::kStage+u::kMax))&&n==4096);if(writes++==fail)return false;std::fill_n(flash.data()+at,at==u::kMeta?metadata_erase_bytes:n,255);return true;}
 static bool program(uint32_t at,const uint8_t*p,size_t n){assert((at==u::kMeta||(at>=u::kStage&&at+n<=u::kStage+u::kMax))&&n==256);if(writes++==fail)return false;for(size_t i=0;i<n;++i)flash[at+i]&=p[i];return true;}
};int Flash::writes=0;int Flash::fail=-1;
// Digest test double checks every staged byte. The target uses the Pico SHA-256 adapter.
struct Digest {static bool sha256(const uint8_t*p,size_t n,uint8_t*out){bool same=n==reference.size()&&!std::memcmp(p,reference.data(),n);std::memset(out,same?0xab:0,32);return true;}};
using Session=u::Session<Flash,Digest>;
u::Release release(){u::Release r;r.size=reference.size();r.address=0x10000000+u::kApp;r.abi=1;std::strcpy(r.target,"slofo-rp2350-matrix");std::strcpy(r.hardware,"waveshare-rp2350-matrix");std::strcpy(r.version,u::kVersion);std::memset(r.sha256,'a',64);for(unsigned i=1;i<64;i+=2)r.sha256[i]='b';return r;}
void setup(){std::fill(flash.begin(),flash.end(),255);Flash::writes=0;Flash::fail=-1;uint32_t sp=0x20082000,pc=u::kRunBase+0x81;std::memcpy(reference.data(),&sp,4);std::memcpy(reference.data()+4,&pc,4);std::memcpy(reference.data()+80,u::kAbi,sizeof(u::kAbi));std::memcpy(reference.data()+120,u::kVersion,sizeof(u::kVersion));}
void transfer(Session&s){for(uint32_t at=0;at<reference.size();at+=256)assert(s.chunk(at/256,at,reference.data()+at,std::min<size_t>(256,reference.size()-at),10+at));}
int main(){
 // A silent or partial erase must never authorize staging over a previous commit.
 for (size_t erased : {size_t(0), size_t(1), size_t(u::kSector-1)}) {
  setup();
  auto request=release();
  Session previous;
  assert(previous.begin(request,0));
  transfer(previous);
  assert(previous.finish(request.sha256,5000));
  flash[u::kMeta+u::kSector-1]=0;
  const auto before=flash;
  Flash::metadata_erase_bytes=erased;
  Session retry;
  assert(!retry.begin(request,6000) && !retry.active && !retry.committed);
  assert(!retry.chunk(0,0,reference.data(),256,6001));
  assert(std::equal(flash.begin()+u::kStage,flash.begin()+u::kStage+u::kMax,before.begin()+u::kStage));
  Flash::metadata_erase_bytes=u::kSector;
  assert(retry.begin(request,7000));
  transfer(retry);
  assert(retry.finish(request.sha256,8000));
 }
 setup();auto r=release();Session s;assert(s.begin(r,1));assert(!s.begin(r,2));assert(!s.chunk(1,0,reference.data(),256,3));assert(!s.chunk(0,1,reference.data(),256,3));assert(!s.chunk(1,256,reference.data(),256,3));assert(!s.finish(r.sha256,4));assert(s.chunk(0,0,reference.data(),256,5));assert(s.chunk(0,0,reference.data(),256,6));assert(s.offset==256);auto bad=reference;bad[0]^=1;assert(!s.chunk(0,0,bad.data(),256,7));for(uint32_t at=256;at<reference.size();at+=256)assert(s.chunk(at/256,at,reference.data()+at,std::min<size_t>(256,reference.size()-at),10));assert(!s.finish("bad",20));flash[u::kStage+999]^=1;assert(!s.finish(r.sha256,20));flash[u::kStage+999]^=1;assert(s.finish(r.sha256,20));assert(u::valid(*reinterpret_cast<const u::Record*>(flash.data()+u::kMeta)));s.abort();assert(s.committed&&s.active);assert(!s.begin(r,21));
 for(unsigned variant=0;variant<8;++variant){setup();auto invalid=release();if(variant==0)invalid.size=u::kMax+1;if(variant==1)invalid.address+=256;if(variant==2)invalid.abi=2;if(variant==3)invalid.hardware[0]='x';if(variant==4)std::strcpy(invalid.version,"2026.12.19.9");if(variant==5)invalid.sha256[0]='G';if(variant==6)std::strcpy(invalid.version,"4294967296.0.0.0");if(variant==7)invalid.size=87352;Session x;assert(!x.begin(invalid,0));assert(Flash::writes==0);}
 setup();Session timeout;assert(timeout.begin(r,0));timeout.expire(120001);assert(!timeout.active);assert(timeout.begin(r,120002));timeout.abort();assert(!timeout.active);
 const int transfer_writes=3+reference.size()/256;for(int cut=0;cut<=transfer_writes;++cut){setup();Session x;Flash::fail=cut;bool ok=x.begin(r,0);if(ok){bool all=true;for(uint32_t at=0;at<reference.size();at+=256)if(!x.chunk(at/256,at,reference.data()+at,std::min<size_t>(256,reference.size()-at),1)){all=false;break;}if(all)x.finish(r.sha256,2);}assert(x.committed==(cut==transfer_writes));if(!x.committed)assert(!u::valid(*reinterpret_cast<const u::Record*>(flash.data()+u::kMeta)));for(uint32_t i=0;i<u::kApp;++i)assert(flash[i]==255);for(uint32_t i=u::kReserved;i<u::kFlashSize;++i)assert(flash[i]==255);}
 slofo_wire::Decoder d;uint8_t wire[4690];const char message[]="{\"op\":\"identity\",\"request\":1}";size_t n=slofo_wire::encode(message,std::strlen(message),wire,sizeof(wire));assert(n);bool complete=false;for(size_t i=0;i<n;++i){d.feed(0xf8,1);if(d.feed(wire[i],1))complete=true;}assert(complete&&!std::strcmp(d.json,message));d.feed(0xf0,0);d.expire(1001);assert(d.rejected);d.feed(0xf0,0);for(unsigned i=1;i<5;++i)d.feed(wire[i],0);for(unsigned i=0;i<6000;++i)d.feed(1,0);assert(d.rejected>=2);
 puts("SloFo update session: bounds, identity metadata, version, strict chunks, duplicates, verification, commit failures, timeout and wire framing passed");
}
