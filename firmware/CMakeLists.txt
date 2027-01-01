cmake_minimum_required(VERSION 3.13)
set(PICO_BOARD slow_lfo_rp2350_matrix CACHE STRING "SloLFO Waveshare RP2350-Matrix")
set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards CACHE STRING "Local board headers")
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(slow_lfo C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()
if(NOT TARGET tinyusb_device)
    message(FATAL_ERROR "TinyUSB is required for USB BOOTSEL recovery. Set PICO_TINYUSB_PATH or initialize the SDK TinyUSB submodule.")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(slow_lfo main.cpp usb_descriptors.c)
# Reserve all of RP2350 scratch Y for core 0, including nested control service
# during FRAM transactions and USB interrupts. The loader has its own budget.
target_compile_definitions(slow_lfo PRIVATE PICO_STACK_SIZE=4096)
target_link_libraries(slow_lfo pico_stdlib pico_rand hardware_pwm hardware_spi hardware_pio hardware_clocks hardware_i2c hardware_flash hardware_sync hardware_watchdog tinyusb_device tinyusb_board pico_sha256 pico_usb_reset)
target_include_directories(slow_lfo PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${CMAKE_CURRENT_LIST_DIR}/../third_party/ArduinoJson/src)
target_compile_definitions(slow_lfo PRIVATE PICO_ENABLE_USB_RESET_VIA_BAUD_RATE=1 PICO_ENABLE_USB_RESET_VIA_VENDOR_INTERFACE=1 PICO_USB_RESET_SUPPORT_MS_OS_20_DESCRIPTOR=1 PICO_USB_RESET_MS_OS_20_DESCRIPTOR_ITF=4)
# Keep the SDK's USB BOOTSEL reset available after the first install.
pico_enable_stdio_usb(slow_lfo 1)
pico_enable_stdio_uart(slow_lfo 0)
option(SLOW_LFO_UF2 "Also copy the full installer to slow_lfo.uf2" OFF)
add_custom_command(TARGET slow_lfo POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:slow_lfo> ${CMAKE_CURRENT_BINARY_DIR}/slow_lfo.bin
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_LIST_DIR}/check_image.py ${CMAKE_CURRENT_BINARY_DIR}/slow_lfo.bin
    VERBATIM)

# The active app never overwrites this resident loader during MIDI updates.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/app_link ${CMAKE_CURRENT_BINARY_DIR}/loader_link)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/app_link/pico_flash_region.ld "FLASH(rx) : ORIGIN = 0x10000000, LENGTH = 0x1f0000\n")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/loader_link/pico_flash_region.ld "FLASH(rx) : ORIGIN = 0x10000000, LENGTH = 0x10000\n")
pico_add_linker_script_override_path(slow_lfo ${CMAKE_CURRENT_BINARY_DIR}/app_link FILES pico_flash_region.ld)
add_executable(slofo_loader loader/main.cpp)
target_include_directories(slofo_loader PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(slofo_loader PRIVATE pico_stdlib hardware_flash hardware_sync pico_bootrom)
pico_enable_stdio_usb(slofo_loader 0)
pico_enable_stdio_uart(slofo_loader 0)
pico_add_linker_script_override_path(slofo_loader ${CMAKE_CURRENT_BINARY_DIR}/loader_link FILES pico_flash_region.ld)
add_custom_command(TARGET slofo_loader POST_BUILD COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:slofo_loader> ${CMAKE_CURRENT_BINARY_DIR}/slofo_loader.bin VERBATIM)
add_custom_target(slofo_update_package ALL
 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_LIST_DIR}/package_update.py --app ${CMAKE_CURRENT_BINARY_DIR}/slow_lfo.bin --loader ${CMAKE_CURRENT_BINARY_DIR}/slofo_loader.bin --output ${CMAKE_CURRENT_BINARY_DIR}/release
 COMMAND ${CMAKE_COMMAND} -E echo "Install release/SloFO.uf2 (resident loader and application)"
 DEPENDS slow_lfo slofo_loader VERBATIM)
if(SLOW_LFO_UF2)
    add_custom_command(TARGET slofo_update_package POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_BINARY_DIR}/release/SloFO.uf2
            ${CMAKE_CURRENT_BINARY_DIR}/slow_lfo.uf2
        VERBATIM)
endif()
