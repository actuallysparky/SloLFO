#!/usr/bin/env python3
"""RP2350 pin/build invariants plus behavioral tests of actual shared firmware code."""
from pathlib import Path
import os
import platform
import shlex
import subprocess
import sys
import tempfile
import hashlib

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / 'firmware/main.cpp').read_text()
BOARD = (ROOT / 'firmware/boards/slow_lfo_rp2350_matrix.h').read_text()
CMAKE = (ROOT / 'firmware/CMakeLists.txt').read_text()
assert 'pico_board_cmake_set(PICO_PLATFORM, rp2350)' in BOARD
assert 'PICO_DEFAULT_WS2812_PIN 25' in BOARD
assert 'set(PICO_BOARD slow_lfo_rp2350_matrix' in CMAKE
assert 'pico_enable_stdio_usb(slow_lfo 1)' in CMAKE
assert 'for (Color color : frame)' in SOURCE and 'rgb(color)<<8u' in SOURCE
assert '(uint32_t(c.r)<<16)|(uint32_t(c.g)<<8)|c.b' in SOURCE
assert 'constexpr uint PWM_SINE = 10, PWM_TRI = 11, PWM_SQUARE = 12;' in SOURCE
assert 'constexpr uint ENC_A = 13, ENC_B = 14, ENC_PUSH = 15;' in SOURCE
assert 'constexpr uint LED_PIN = 25;' in SOURCE
assert 'constexpr uint FRAM_MISO = 16, FRAM_CS = 17, FRAM_SCK = 18, FRAM_MOSI = 19;' in SOURCE
assert 'constexpr uint64_t MONTH_US = 30ULL * DAY_US;' in SOURCE
assert 'constexpr uint64_t PERIOD_MIN_US = 60ULL * SECOND_US;' in SOURCE
assert 'constexpr uint64_t PERIOD_MAX_US = 64ULL * MONTH_US;' in SOURCE
assert 'constexpr uint64_t STEP_US[4] = {60ULL * SECOND_US, 3600ULL * SECOND_US, DAY_US / 2, MONTH_US};' in SOURCE
# Approved no-reserve migration replaces the obsolete reserve-specific assertions.
for removed in ('reserve_ready', 'power_failed', 'adc_read(', 'adc_init(', 'flash_range_',
                'flash_safe_execute(', 'watchdog_reboot(', 'charge_spiral(', 'HOUR_US'):
    assert removed not in SOURCE, removed
assert 'hardware_spi' in CMAKE and 'hardware_adc' not in CMAKE
assert 'check_image.py' in CMAKE
assert 'next_sample = now + 2000;' in SOURCE and 'next_wave = now + 10000;' in SOURCE
assert SOURCE.count('journal.append(') == 1
assert 'if (checkpoints.due(now) && !storage_error)' in SOURCE
assert 'pwm_set_mask_enabled(' in SOURCE and 'pwm_set_counter(sine_slice, 0)' in SOURCE
assert 'spi_write_blocking' not in SOURCE and 'pio_sm_put_blocking' not in SOURCE

# Workspace builds must use verified external storage; standalone checkouts may
# supply their own build location or use a disposable host-test directory.
resolver = next((p / 'shell/storage/build_storage_migrate.py' for p in ROOT.parents
                 if (p / 'shell/storage/build_storage_migrate.py').is_file()), None)
if os.environ.get('SLOFO_HOST_TEST_BUILD'):
    build = Path(os.environ['SLOFO_HOST_TEST_BUILD'])
elif resolver:
    build = Path(subprocess.check_output(['/usr/bin/python3', str(resolver), 'path',
        '--destination', 'slofo/firmware/host-tests/' + hashlib.sha256(str(ROOT).encode()).hexdigest()[:12], '--create'], text=True).strip())
else:
    temporary_build = tempfile.TemporaryDirectory(prefix='slofo-host-tests-')
    build = Path(temporary_build.name)
build.mkdir(parents=True, exist_ok=True)
env = os.environ.copy()
# This host's default SDK can have incompatible TAPI metadata; use the documented
# installed compatible SDK only when the caller has not explicitly selected one.
compatible = Path('/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX26.5.sdk')
if platform.system() == 'Darwin' and 'SDKROOT' not in env and compatible.exists():
    env['SDKROOT'] = str(compatible)
compiler = shlex.split(env.get('CXX', 'c++'))
command = compiler + ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                      '-g', str(ROOT / 'firmware/test_state.cpp'), '-o', str(build / 'test_state')]
print('Host compile:', shlex.join(command), flush=True)
subprocess.run(command, check=True, env=env)
subprocess.run([str(build / 'test_state')], check=True, env=env)
print('RP2350 no-reserve SPI FRAM, waveform and encoder contracts passed')

assert "slolfo::storage_indicator(frame[63],storage_error,boot_result,now-display_boot_us)" in SOURCE
warning_test = build / "test_storage_indicator"
subprocess.run(compiler + ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-g",
    str(ROOT / "firmware/test_storage_indicator.cpp"), "-o", str(warning_test)], check=True, env=env)
subprocess.run([str(warning_test)], check=True, env=env)

assert SOURCE.index("slolfo::entry_rainbow_frame<Color>") < SOURCE.index("frame[63]=slolfo::storage_indicator")
assert SOURCE.count("glacial_entered_us=now;")==1
rainbow_test = build / "test_entry_rainbow"
subprocess.run(compiler + ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-g",
    str(ROOT / "firmware/test_entry_rainbow.cpp"), "-o", str(rainbow_test)], check=True, env=env)
subprocess.run([str(rainbow_test)], check=True, env=env)
print("One-second entry rainbow: color/time/spatial checks passed.")

glacial_test = build / "test_glacial"
subprocess.run(compiler + ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-g",
    str(ROOT / "firmware/test_glacial.cpp"), "-o", str(glacial_test)], check=True, env=env)
subprocess.run([str(glacial_test)], check=True, env=env)

# USB firmware staging is authorized; performance persistence stays in FRAM.
assert 'midi_update.paused()' in SOURCE
pause = SOURCE[SOURCE.index('midi_update.service('):SOURCE.index('if(midi_update.paused())')]
assert 'encoder.cancel_for_update()' in pause and 'mode_hold_preview = false' in pause
assert 'pwm_set_gpio_level(pin, slolfo::zero_cv_duty)' in pause
assert 'PICO_STACK_SIZE=4096' in CMAKE
assert 'PICO_ENABLE_USB_RESET_VIA_VENDOR_INTERFACE=1' in CMAKE
for name in ('test_update_layout','test_update_session'):
    exe=build/name
    subprocess.run(compiler + ['-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-g',str(ROOT/'firmware'/(name+'.cpp')),'-o',str(exe)],check=True,env=env)
    subprocess.run([str(exe)],check=True,env=env)

# Exercise the actual SysEx runtime/parser with bounded hardware test doubles.
exe=build/'test_update_runtime'
subprocess.run(compiler + ['-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-g', '-I'+str(ROOT/'firmware/tests/runtime_stubs'), '-I'+str(ROOT/'third_party/ArduinoJson/src'),str(ROOT/'firmware/test_update_runtime.cpp'),'-o',str(exe)],check=True,env=env)
subprocess.run([str(exe)],check=True,env=env)

# Keep existing registered application recognition and picotool recovery viable.
usb=(ROOT/'firmware/usb_descriptors.c').read_text()
assert '.idVendor = 0x2e8a, .idProduct = 0x0009,' in usb
assert 'TUD_RPI_RESET_DESCRIPTOR(ITF_RESET, 6)' in usb
assert 'ITF_MIDI_STREAM, ITF_RESET, ITF_TOTAL' in usb

subprocess.run([sys.executable, str(ROOT/'firmware/test_update_package.py')], check=True)

exe=build/'test_fram_self_test'
subprocess.run(compiler + ['-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-g',str(ROOT/'firmware/test_fram_self_test.cpp'),'-o',str(exe)],check=True,env=env)
subprocess.run([str(exe)],check=True,env=env)
assert SOURCE.index('journal.test_firmware(') < SOURCE.index('init_leds(); init_pwm();')
assert SOURCE.index('slolfo::fram_self_test_check(frame,') < SOURCE.index('frame[63]=slolfo::storage_indicator')
assert 'mode_hold_preview || display_view != 0' in SOURCE

# Factory-tested scale handoffs and non-blocking, outgoing-unit display geometry.
exe=build/'test_scale_controls'
subprocess.run(compiler + ['-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-g',str(ROOT/'firmware/test_scale_controls.cpp'),'-o',str(exe)],check=True,env=env)
subprocess.run([str(exe)],check=True,env=env)
turn=SOURCE[SOURCE.index('void turn(int dir'):SOURCE.index('slolfo::EncoderInput encoder;')]
assert turn.index('reanchor(now)') < turn.index('slolfo::step_scale(')
assert 'scale_transition.begin(before,previous_unit,dir,' in turn
assert 'scale_transition.active(now) ? 20000' in SOURCE
assert 'slolfo::period_frame(' in SOURCE and 'scale_transition.cancel()' in SOURCE
