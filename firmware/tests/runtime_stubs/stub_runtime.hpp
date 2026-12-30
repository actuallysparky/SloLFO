#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <vector>
#include <cassert>
namespace stub {
inline std::vector<uint8_t> flash(16*1024*1024,255);
inline unsigned erases=0,programs=0,pauses=0;
inline uint64_t micros=1000000, programLatencyUs=0;
inline uint32_t txLimit=UINT32_MAX;
inline unsigned reboots=0;
}
#define XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE XIP_BASE
#define XIP_BASE (reinterpret_cast<uintptr_t>(stub::flash.data()))
inline uint64_t time_us_64(){return stub::micros;}
inline void tud_task(){}
inline bool tud_mounted(){return true;}
inline bool tud_midi_packet_read(uint8_t*){return false;}
inline uint32_t tud_midi_stream_write(uint8_t,const uint8_t*,uint32_t n){return n<stub::txLimit?n:stub::txLimit;}
inline uint32_t save_and_disable_interrupts(){return 0;}
inline void restore_interrupts(uint32_t){}
inline void flash_range_erase(uint32_t at,size_t n){assert(at+n<=stub::flash.size());++stub::erases;std::memset(stub::flash.data()+at,255,n);}
inline void flash_range_program(uint32_t at,const uint8_t*p,size_t n){assert(at+n<=stub::flash.size());++stub::programs;std::memcpy(stub::flash.data()+at,p,n);stub::micros+=stub::programLatencyUs;}
inline void watchdog_reboot(uint32_t,uint32_t,uint32_t){++stub::reboots;}
inline void reset_usb_boot(uint32_t,uint32_t){assert(false&&"unexpected recovery");}
inline void pico_get_unique_board_id_string(char*out,size_t n){assert(n>=17);std::memcpy(out,"0123456789abcdef",17);}
constexpr int SHA256_BIG_ENDIAN=0,PICO_OK=0;
struct pico_sha256_state_t{};struct sha256_result_t{uint8_t bytes[32];};
inline int pico_sha256_try_start(pico_sha256_state_t*,int,bool){return 0;}
inline void pico_sha256_update_blocking(pico_sha256_state_t*,const uint8_t*,size_t){}
inline void pico_sha256_finish(pico_sha256_state_t*,sha256_result_t*r){std::memset(r,0,sizeof(*r));}
