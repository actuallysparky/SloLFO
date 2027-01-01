// Compile the actual runtime and actual ArduinoJson against non-hardware adapters.
// Stub digest is intentionally not image-verification evidence (Session tests own it).
#include "midi_update.hpp"
#include <string>
#include <iostream>
using namespace slofo_midi;
JsonDocument transact(Runtime&r,const std::string&text,bool answered=true){
 uint8_t wire[slofo_wire::kMaxWire];auto n=slofo_wire::encode(text.data(),text.size(),wire,sizeof(wire));assert(n);bool ready=false;
 for(size_t i=0;i<n;++i)ready=r.decoder.feed(wire[i],1000)||ready;
 assert(ready);r.txLength=r.txOffset=0;r.handle([]{++stub::pauses;});
 JsonDocument reply;if(!answered){assert(!r.txLength);return reply;}
 assert(r.txLength);slofo_wire::Decoder decoded;ready=false;for(size_t i=0;i<r.txLength;++i)ready=decoded.feed(r.wire[i],1000)||ready;
 assert(ready);assert(!deserializeJson(reply,decoded.json));assert(reply["request"]==7);assert(reply["uid"]=="0123456789abcdef");return reply;
}
std::string request(const char*op,const char*data,const char*uid="0123456789abcdef"){
 return std::string("{\"request\":7,\"op\":\"")+op+"\",\"uid\":\""+uid+"\",\"data\":"+data+"}";
}
int main(){
 // A slow hash/flash commit must not consume the reply delivery window.
 {u::RestartGrace g;assert(!g.ready(1000,true));g.arm(1800);
  assert(!g.ready(2400,false));assert(!g.ready(3000,true));
  assert(!g.ready(3999,true));assert(g.ready(4000,true));}
 // The reboot remains bounded even if a host disappears or never drains.
 {u::RestartGrace g;g.arm(100);assert(!g.ready(5099,false));assert(g.ready(5100,false));}
 {u::RestartGrace g;g.arm(UINT32_MAX-200);assert(!g.ready(UINT32_MAX-100,true));assert(!g.ready(898,true));assert(g.ready(899,true));}

 {Arena arena;for(size_t n:{1u,4u,8u,17u,256u}){void*p=arena.allocate(n);assert(p&&reinterpret_cast<uintptr_t>(p)%alignof(max_align_t)==0);std::memset(p,0x5a,n);auto*q=arena.reallocate(p,n+4);assert(q&&reinterpret_cast<uintptr_t>(q)%alignof(max_align_t)==0);for(size_t i=0;i<n;++i)assert(static_cast<uint8_t*>(q)[i]==0x5a);}assert(!arena.allocate(SIZE_MAX));assert(!arena.allocate(24577));}
 Runtime r;r.init();auto identity=transact(r,request("identity","{\"protocol\":1}"));assert(identity["op"]=="identity");assert(identity["data"]["model"]=="slofo");assert(identity["data"]["hardware"]=="waveshare-rp2350-matrix");assert(identity["data"]["capabilities"]["update"]=="sysex");assert(identity["data"]["capabilities"]["settings"]==false);
 assert(transact(r,request("identity","{\"protocol\":\"1\"}"))["op"]=="error");
 transact(r,request("update.abort","{}","wrong-uid"),false);transact(r,"{\"request\":-1,\"op\":\"identity\",\"data\":{\"protocol\":1}}",false);
 assert(transact(r,request("settings.write","{}"))["op"]=="error");assert(!stub::erases&&!stub::programs&&!stub::pauses);
 JsonDocument rel;auto release=rel.to<JsonObject>();release["size"]=4096;release["address"]=0x10010000u;release["abi"]=1;release["target"]="slofo-rp2350-matrix";release["hardware"]="waveshare-rp2350-matrix";release["version"]=u::kVersion;release["sha256"]=std::string(64,'0');
 auto stringify=[](const JsonDocument&d){std::string s;serializeJson(d,s);return s;};
 // A flat release is the wrong browser protocol shape and must not touch flash.
 assert(transact(r,request("update.begin",stringify(rel).c_str()))["op"]=="error");
 for(auto pair:{std::pair<const char*,const char*>("size","512"),{"address","268500992"},{"abi","1"}}){JsonDocument bad;bad["release"].set(rel);bad["release"][pair.first]=pair.second;assert(transact(r,request("update.begin",stringify(bad).c_str()))["op"]=="error");}
 JsonDocument wrong;wrong["release"].set(rel);wrong["release"]["target"]="bearamin-virtual-rp2040";assert(transact(r,request("update.begin",stringify(wrong).c_str()))["op"]=="error");assert(!stub::erases&&!stub::programs&&!stub::pauses);
 JsonDocument good;good["release"].set(rel);auto begun=transact(r,request("update.begin",stringify(good).c_str()));assert(begun["op"]=="update.begin"&&begun["data"]["chunkSize"]==256);assert(stub::erases==1&&!stub::programs&&stub::pauses==1&&r.paused());
 JsonDocument chunk;chunk["sequence"]=0;chunk["offset"]=0;auto bytes=chunk["bytes"].to<JsonArray>();for(unsigned i=0;i<256;++i)bytes.add(i);
 for(auto key:{"offset","sequence"}){JsonDocument bad;bad.set(chunk);bad[key]="0";assert(transact(r,request("update.chunk",stringify(bad).c_str()))["op"]=="error");bad[key]=-1;assert(transact(r,request("update.chunk",stringify(bad).c_str()))["op"]=="error");}
 for(const char*badByte:{"256","-1","0.5","true","\"1\""}){JsonDocument bad;bad.set(chunk);JsonDocument v;assert(!deserializeJson(v,badByte));bad["bytes"][128].set(v.as<JsonVariantConst>());assert(transact(r,request("update.chunk",stringify(bad).c_str()))["op"]=="error");}
 assert(stub::erases==1&&!stub::programs&&r.session.offset==0);
 auto ack=transact(r,request("update.chunk",stringify(chunk).c_str()));assert(ack["op"]=="update.chunk"&&ack["data"]["offset"]==256);assert(stub::erases==2&&stub::programs==1);
 assert(transact(r,request("update.finish","{\"sha256\":true}"))["op"]=="error");
 assert(transact(r,request("update.abort","{}"))["data"]["ok"]==true);
 assert(!r.paused());
 // ABI 1 routes by the decoded C string up to its first NUL.
 assert(transact(r,request("update.begin",stringify(good).c_str()))["op"]=="update.begin");
 assert(r.paused());
 assert(transact(r,request("update.abort","{}","0123456789abcdef\\u0000suffix"))["data"]["ok"]==true);
 assert(!r.paused());
 // Exercise the real finish handler and service loop. The metadata flash
 // program stalls longer than the previous 500ms timeout; partial USB writes
 // must still get a full post-drain grace period.
 assert(transact(r,request("update.begin",stringify(good).c_str()))["op"]=="update.begin");
 uint8_t image[4096]{};uint32_t sp=0x20001000u,pc=0x10000101u;
 std::memcpy(image,&sp,4);std::memcpy(image+4,&pc,4);
 std::memcpy(image+64,u::kAbi,sizeof(u::kAbi));
 std::memcpy(image+128,u::kVersion,sizeof(u::kVersion));
 for(unsigned i=0;i<16;++i)assert(r.session.chunk(i,i*256,image+i*256,256,1000));
 stub::programLatencyUs=900000;
 std::string finishData="{\"sha256\":\""+std::string(64,'0')+"\"}";
 auto finish=transact(r,request("update.finish",finishData.c_str()));
 assert(finish["data"]["ok"]==true&&r.session.committed&&r.restart.armed);
 auto doneAt=stub::micros;assert(r.restart.deadline==uint32_t(doneAt/1000)+5000);
 stub::micros=doneAt+600000;stub::txLimit=1;r.service([]{});assert(!stub::reboots&&r.txLength);
 stub::micros=doneAt+800000;stub::txLimit=UINT32_MAX;r.service([]{});assert(!stub::reboots&&!r.txLength);
 stub::micros=doneAt+1799000;r.service([]{});assert(!stub::reboots);
 stub::micros=doneAt+1800000;r.service([]{});assert(stub::reboots==1);
 std::cout<<"Actual runtime JSON/SysEx: identity, UID gate, nested release, strict chunk types, invalid inputs before flash, valid begin/chunk ACK and arena alignment passed\n";
}
