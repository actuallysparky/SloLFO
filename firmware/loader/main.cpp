#include "pico/stdlib.h"
#include "pico/bootrom.h"
#include "boot/picoboot_constants.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "hardware/structs/watchdog.h"
#include "update_layout.hpp"
namespace u=slofo_update;
alignas(4) static uint8_t sector[4096];
alignas(4) static uint8_t workarea[3328];
int main(){
 constexpr uint32_t cookie=0x534c4642;
 if(watchdog_caused_reboot() && watchdog_hw->scratch[0]==cookie){
  volatile uint32_t*report=reinterpret_cast<volatile uint32_t*>(0x20080000);
  report[0]=cookie;report[1]=watchdog_hw->scratch[1];
  const uint32_t stage=watchdog_hw->scratch[1];
  watchdog_hw->scratch[0]=0;
  rom_reboot(REBOOT2_FLAG_REBOOT_TYPE_BOOTSEL|REBOOT2_FLAG_NO_RETURN_ON_SUCCESS,1,0,stage);
  while(true)tight_loop_contents();
 }
 const auto read=[](uint32_t offset){return reinterpret_cast<const uint8_t*>(XIP_BASE+offset);};
 const auto&r=*reinterpret_cast<const u::Record*>(read(u::kMeta));
 // New factory images have erased metadata. Bad/torn metadata likewise cannot
 // authorize a copy; the previously installed app can still boot if intact.
 if(u::valid(r) && !u::install(r,read,[](uint32_t off,size_t n){auto irq=save_and_disable_interrupts();flash_range_erase(off,n);restore_interrupts(irq);return true;},[](uint32_t off,const uint8_t*p,size_t n){auto irq=save_and_disable_interrupts();flash_range_program(off,p,n);restore_interrupts(irq);return true;},sector))reset_usb_boot(0,0);
 const auto*app=read(u::kApp);
 if(!u::vectors(app,u::kMax)||!u::marker(app,u::kMax,u::kAbi,sizeof(u::kAbi)))reset_usb_boot(0,0);
 // RP2350 IMAGE_DEF/secure Arm launch is owned by the ROM. In particular, do
 // not reuse the RP2040 vector+256 handoff or reinitialize RCP state manually.
 watchdog_hw->scratch[0]=cookie;watchdog_hw->scratch[1]=0;
 watchdog_enable(5000,true);
 rom_chain_image(workarea,sizeof(workarea),XIP_BASE+u::kApp,u::valid(r)?u::launch_window(r.size):u::kMax);
 reset_usb_boot(0,0); // ROM rejected the image: retain physical USB recovery.
}
