#pragma once
#include "tusb.h"
#include "ArduinoJson.h"
#include "update_wire.hpp"
#include "update_session.hpp"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "pico/unique_id.h"
#include "pico/bootrom.h"
#include "pico/sha256.h"
namespace slofo_midi {
namespace u=slofo_update;
struct Flash {
 static const uint8_t*read(uint32_t at){return reinterpret_cast<const uint8_t*>(XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE+at);}
 static bool erase(uint32_t at,size_t n){if((at!=u::kMeta&&(at<u::kStage||at+n>u::kStage+u::kMax))||n!=4096||at%4096)return false;auto irq=save_and_disable_interrupts();flash_range_erase(at,n);restore_interrupts(irq);tud_task();return true;}
 static bool program(uint32_t at,const uint8_t*p,size_t n){if((at!=u::kMeta&&(at<u::kStage||at+n>u::kStage+u::kMax))||n!=256||at%256)return false;auto irq=save_and_disable_interrupts();flash_range_program(at,p,n);restore_interrupts(irq);return true;}
};
struct Digest {static bool sha256(const uint8_t*p,size_t n,uint8_t*out){pico_sha256_state_t state{};if(pico_sha256_try_start(&state,SHA256_BIG_ENDIAN,false)!=PICO_OK)return false;sha256_result_t result;pico_sha256_update_blocking(&state,p,n);pico_sha256_finish(&state,&result);std::memcpy(out,result.bytes,32);return true;}};
struct Arena:ArduinoJson::Allocator {
 alignas(max_align_t) uint8_t bytes[24576];size_t used=0;
 void*allocate(size_t n)override{if(n>sizeof(bytes)-16)return nullptr;size_t total=(n+16+15)&~size_t(15);if(total>sizeof(bytes)-used)return nullptr;auto p=bytes+used;used+=total;*reinterpret_cast<size_t*>(p)=n;return p+16;}
 void deallocate(void*)override{}
 void*reallocate(void*p,size_t n)override{if(!p)return allocate(n);void*q=allocate(n);if(q)std::memcpy(q,p,std::min(n,*reinterpret_cast<size_t*>(static_cast<uint8_t*>(p)-16)));return q;}
};
struct Runtime {
 u::Session<Flash,Digest> session;
 u::RestartGrace restart;
 Arena arena;slofo_wire::Decoder decoder;
 char uid[17]{},json[slofo_wire::kMaxJson+1]{};uint8_t wire[slofo_wire::kMaxWire]{};size_t txLength=0,txOffset=0;
 bool pending=false;uint32_t recoveryAt=0;
 void init(){pico_get_unique_board_id_string(uid,sizeof(uid));}
 bool paused()const{return session.active||session.committed;}
 void fail(JsonDocument&r,const char*text){r["op"]="error";r["error"]=text;r.remove("data");}
 template<size_t N>bool copy(char(&out)[N],JsonVariantConst v){if(!v.is<const char*>())return false;const char*s=v.as<const char*>();if(std::strlen(s)>=N)return false;std::strcpy(out,s);return true;}
 template<class Pause>void handle(Pause pause){
  pending=false;arena.used=0;JsonDocument req(&arena),reply(&arena);
  if(deserializeJson(req,decoder.json,DeserializationOption::NestingLimit(6))||!req["request"].is<uint32_t>()||!req["op"].is<const char*>())return;
  const char*op=req["op"];if(std::strlen(op)>40)return;
  if(std::strcmp(op,"identity")&&(!req["uid"].is<const char*>()||std::strcmp(req["uid"],uid)))return;
  reply["op"]=op;reply["request"]=req["request"];reply["uid"]=uid;auto data=reply["data"].to<JsonObject>();uint32_t now=time_us_64()/1000;
  if(!std::strcmp(op,"identity")){
   if(!req["data"]["protocol"].is<int>()||req["data"]["protocol"].as<int>()!=1)fail(reply,"Unsupported protocol.");
   else{data["protocol"]=1;data["uid"]=uid;data["model"]="slofo";data["hardware"]="waveshare-rp2350-matrix";data["version"]=u::kVersion;data["build"]=u::kBuild;data["transport"]="USB MIDI";data["updateAbi"]=u::kAbi;auto c=data["capabilities"].to<JsonObject>();c["settings"]=false;c["field"]=false;c["diagnostics"]=false;c["display"]=false;c["ble"]=false;c["update"]="sysex";c["updateAbi"]=1;c["updateChunkSize"]=256;c["bootSel"]=true;}
  }else if(!std::strcmp(op,"update.begin")){
   auto r=req["data"]["release"].as<JsonObjectConst>();u::Release release;uint8_t hash[32];
   bool ok=r["size"].is<uint32_t>()&&r["address"].is<uint32_t>()&&r["abi"].is<uint32_t>()&&copy(release.target,r["target"])&&copy(release.hardware,r["hardware"])&&copy(release.version,r["version"])&&copy(release.sha256,r["sha256"]);
   release.size=r["size"]|0u;release.address=r["address"]|0u;release.abi=r["abi"]|0u;
   if(!ok||session.active||session.committed||!u::eligible(release,hash))fail(reply,"Firmware does not match this SloFo, or an update is already active.");
   else{pause();if(!session.begin(release,now))fail(reply,"Could not prepare firmware staging. Try again.");else{data["chunkSize"]=256;data["offset"]=0;}}
  }else if(!std::strcmp(op,"update.chunk")){
   auto a=req["data"]["bytes"].as<JsonArrayConst>();alignas(4)uint8_t bytes[256];bool ok=a.size()>0&&a.size()<=sizeof(bytes)&&req["data"]["sequence"].is<uint32_t>()&&req["data"]["offset"].is<uint32_t>();unsigned n=0;
   if(ok)for(auto b:a){if(!b.is<unsigned>()||b.as<unsigned>()>255){ok=false;break;}bytes[n++]=b.as<unsigned>();}
   if(!ok||!session.chunk(req["data"]["sequence"]|0u,req["data"]["offset"]|0u,bytes,n,now))fail(reply,"Update chunk rejected. Reconnect and start again.");else data["offset"]=session.offset;
  }else if(!std::strcmp(op,"update.finish")){
   if(!req["data"]["sha256"].is<const char*>()||!session.finish(req["data"]["sha256"]|"",now))fail(reply,"Firmware verification failed. Start again.");else {restart.arm(uint32_t(time_us_64()/1000));data["ok"]=true;}
  }else if(!std::strcmp(op,"update.abort")){session.abort();data["ok"]=!session.committed;}
  else if(!std::strcmp(op,"update.bootsel")){if(session.committed)fail(reply,"Restart pending.");else{session.abort();recoveryAt=now+500;data["ok"]=true;}}
  else fail(reply,"SloFo uses MIDI for firmware updates only.");
  if(reply.overflowed()||measureJson(reply)>slofo_wire::kMaxJson)return;
  size_t n=serializeJson(reply,json,sizeof(json));txLength=slofo_wire::encode(json,n,wire,sizeof(wire));txOffset=0;
 }
 template<class Pause>void service(Pause pause){
  tud_task();if(!tud_mounted()){session.abort();decoder.reset();pending=false;txLength=txOffset=0;}uint32_t now=time_us_64()/1000;session.expire(now);decoder.expire(now);
  if(!pending&&!txLength){uint8_t packet[4];unsigned count=0;while(count++<32&&tud_midi_packet_read(packet)){if(packet[0]>>4)continue;unsigned cin=packet[0]&15,n=cin==4?3:cin==5?1:cin==6?2:cin==7?3:cin==15?1:0;for(unsigned i=0;i<n;++i)if(decoder.feed(packet[i+1],now)){pending=true;break;}if(pending)break;}}
  if(pending&&!txLength)handle(pause);
  if(txLength){uint32_t n=tud_midi_stream_write(0,wire+txOffset,txLength-txOffset);txOffset+=n;if(txOffset==txLength)txLength=txOffset=0;}
  if(session.committed&&restart.ready(uint32_t(time_us_64()/1000),txLength==0))watchdog_reboot(0,0,0);
  if(recoveryAt&&int32_t(now-recoveryAt)>=0)reset_usb_boot(0,0);
 }
};
}
