#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/i2c.h"
#include "hardware/pio.h"
#include "hardware/pio_instructions.h"
#include "hardware/pwm.h"
#include "hardware/spi.h"
#include "fram_spi.hpp"
#include "encoder.hpp"
#include "idle_bear.hpp"
#include "../experiments/bear-demo/qmi8658.hpp"
#include "glacial.hpp"
#include "entry_rainbow.hpp"
#include "waveforms.hpp"
#include "pico/rand.h"
#include "spi_transport.hpp"
#include "storage_indicator.hpp"
#include "fram_self_test_display.hpp"
#include "midi_update.hpp"
#include "hardware/structs/watchdog.h"


// Current carrier: no reserve/sense circuit; external SPI FRAM persistence only.
namespace {
constexpr uint PWM_SINE = 10, PWM_TRI = 11, PWM_SQUARE = 12;
constexpr uint ENC_A = 13, ENC_B = 14, ENC_PUSH = 15;
constexpr uint LED_PIN = 25;
constexpr uint IMU_SDA = 6, IMU_SCL = 7;
constexpr uint FRAM_MISO = 16, FRAM_CS = 17, FRAM_SCK = 18, FRAM_MOSI = 19;
constexpr uint32_t PWM_TOP = 4095;
constexpr uint64_t SECOND_US = 1000000ULL;
constexpr uint64_t DAY_US = 86400ULL * SECOND_US;
constexpr uint64_t MONTH_US = 30ULL * DAY_US;
constexpr uint64_t PERIOD_MIN_US = 60ULL * SECOND_US;
constexpr uint64_t PERIOD_MAX_US = 64ULL * MONTH_US;
constexpr uint64_t MINIMUM_US[4] = {PERIOD_MIN_US, 3600ULL * SECOND_US, DAY_US, MONTH_US};
constexpr uint64_t MAXIMUM_US[4] = {3600ULL * SECOND_US, DAY_US, 64ULL * DAY_US, PERIOD_MAX_US};
constexpr uint64_t STEP_US[4] = {60ULL * SECOND_US, 3600ULL * SECOND_US, DAY_US / 2, MONTH_US};
constexpr double TAU = 6.283185307179586;
constexpr int MATRIX_SIDE = 8, MATRIX_CELLS = 64;
constexpr int TRIANGLE_PATH_BI[] = {32,24,17,9,2,11,19,28,36,45,53,62,55,47,39};
constexpr int TRIANGLE_PATH_UNI[] = {16,8,9,1,2,3,11,12,20,21,29,30,31,23};

using Color = bear::Color;
constexpr Color UNIT_COLOR[4] = {
    {4, 19, 25},   // minutes: cyan
    {6, 25, 11},   // hours: green
    {25, 16, 3},   // days: amber
    {23, 7, 25},   // months: violet
};

uint64_t period_us = PERIOD_MIN_US;
uint32_t base_phase = 0;
uint64_t anchor_us = 0, display_boot_us = 0;
bool bipolar = slolfo::FACTORY_BIPOLAR;
bool storage_error = false;
bool fram_first_pass = false;
bool led_error = false;
slolfo::BootResult boot_result = slolfo::BootResult::Empty;
uint8_t selected_unit = 0;
uint8_t display_view = 0; // 0 waveform, 1 selector, 2 period
uint64_t view_deadline_us = 0;
bool mode_hold_preview = false;
uint64_t next_wave = 0, next_sample = 0;
void service_controls();
slofo_midi::Runtime midi_update;

struct ImuBus {
    bool read(uint8_t address, uint8_t reg, uint8_t *data, size_t count) {
        service_controls();
        const auto deadline = make_timeout_time_us(2000);
        if (i2c_write_blocking_until(i2c1, address, &reg, 1, true, deadline) != 1) return false;
        return i2c_read_blocking_until(i2c1, address, data, count, false, deadline) == int(count);
    }

    bool write(uint8_t address, uint8_t reg, uint8_t value) {
        service_controls();
        const uint8_t data[]{reg, value};
        return i2c_write_timeout_us(i2c1, address, data, sizeof data, false, 2000) == int(sizeof data);
    }
};

ImuBus imu_bus;
bear::Qmi8658<ImuBus> imu(imu_bus);
bear::MotionDetector motion;
slolfo::IdleBear idle_bear;

void service_idle_bear(uint64_t now) {
    static uint64_t last_sample = 0;
    imu.service(now);
    bear::Vec acceleration{};
    const bool sampled = imu.sample(now, acceleration);
    // The I2C adapter can service the encoder during a transaction.
    // Use a fresh clock value so its activity always precedes this sample.
    const uint64_t completed = time_us_64();
    if (last_sample && (!imu.ready() || now - last_sample > 100000)) {
        motion.reset();
        idle_bear.activity(completed);
        last_sample = 0;
    }
    if (sampled) {
        last_sample = now;
        const float magnitude = bear::norm(acceleration);
        if (magnitude < 0.25f || magnitude > 7.f) {
            motion.reset();
            idle_bear.activity(completed);
            return;
        }
        motion.update(acceleration, now);
        idle_bear.sample(completed, motion.quiet_ms(now), motion.residual);
    }
}

// Hardware adapter; deadline and fault handling are exercised by host tests.
struct SpiHardware {
    void init() {
        gpio_init(FRAM_CS); gpio_put(FRAM_CS, 1); gpio_set_dir(FRAM_CS, GPIO_OUT);
        gpio_pull_up(FRAM_MISO);
        spi_init(spi0, 1000000);
        spi_set_format(spi0, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
        for (uint pin : {FRAM_MISO, FRAM_SCK, FRAM_MOSI}) gpio_set_function(pin, GPIO_FUNC_SPI);
    }
    uint64_t now() { return time_us_64(); }
    void service() { service_controls(); }
    void select() { gpio_put(FRAM_CS, 0); busy_wait_us_32(1); }
    void deselect() { busy_wait_us_32(1); gpio_put(FRAM_CS, 1); busy_wait_us_32(1); }
    bool writable() { return spi_is_writable(spi0); }
    bool readable() { return spi_is_readable(spi0); }
    bool busy() { return spi_is_busy(spi0); }
    void send(uint8_t b) { spi_get_hw(spi0)->dr = b; }
    uint8_t receive() { return uint8_t(spi_get_hw(spi0)->dr); }
    void reset() { spi_deinit(spi0); } // reset flushes FIFOs; storage remains faulted until reboot
};
SpiHardware spi_hardware;
using SpiBus = slolfo::BoundedSpi<SpiHardware>;
SpiBus spi_bus(spi_hardware);
slolfo::Fram<SpiBus> fram(spi_bus);
slolfo::Journal<slolfo::Fram<SpiBus>> journal(fram);
PIO led_pio = pio0;
uint led_sm = 0;
constexpr uint WS_T1=2, WS_T2=5, WS_T3=3;
const uint16_t ws_instructions[] = {
    static_cast<uint16_t>(pio_encode_out(pio_x,1)|pio_encode_sideset(1,0)|pio_encode_delay(WS_T3-1)),
    static_cast<uint16_t>(pio_encode_jmp_not_x(3)|pio_encode_sideset(1,1)|pio_encode_delay(WS_T1-1)),
    static_cast<uint16_t>(pio_encode_jmp(0)|pio_encode_sideset(1,1)|pio_encode_delay(WS_T2-1)),
    static_cast<uint16_t>(pio_encode_nop()|pio_encode_sideset(1,0)|pio_encode_delay(WS_T2-1)),
};
const pio_program ws_program={ws_instructions,4,-1};

uint32_t phase_at(uint64_t now) {
    return slolfo::phase_at({period_us, base_phase, bipolar, selected_unit}, anchor_us, now);
}
void reanchor(uint64_t now) { base_phase=phase_at(now); anchor_us=now; }

slolfo::GlacialBoot glacial_boot;
uint64_t glacial_entered_us=0;
slolfo::GlacialClock glacial_clock;
slolfo::GlacialSample glacial_sample{};
slolfo::GlacialDisplay<Color> glacial_display;
void outputs(uint32_t phase, uint64_t now);
void init_pwm() {
    const uint sine_slice = pwm_gpio_to_slice_num(PWM_SINE);
    const uint square_slice = pwm_gpio_to_slice_num(PWM_SQUARE);
    pwm_config cfg = pwm_get_default_config(); pwm_config_set_wrap(&cfg, PWM_TOP);
    // Round up to the supported 1/16 divider: 1.25 at150MHz =29.297kHz, 12 bits.
    const float divider = std::ceil(float(clock_get_hz(clk_sys)) / ((PWM_TOP + 1) * 30000.0f) * 16) / 16;
    pwm_config_set_clkdiv(&cfg, std::max(1.0f, divider));
    pwm_init(sine_slice, &cfg, false); pwm_init(square_slice, &cfg, false);
    outputs(base_phase,time_us_64());
    pwm_set_counter(sine_slice, 0); pwm_set_counter(square_slice, 0);
    for (uint pin : {PWM_SINE, PWM_TRI, PWM_SQUARE}) gpio_set_function(pin, GPIO_FUNC_PWM);
    anchor_us = time_us_64();
    pwm_set_mask_enabled((1u << sine_slice) | (1u << square_slice));
}
void outputs(uint32_t phase,uint64_t now) {
    std::array<uint16_t,3> duty;
    if (glacial_boot.active) {
        glacial_clock.advance(now);
        glacial_sample=glacial_clock.sample();
        duty=slolfo::glacial_duties(glacial_sample,bipolar);
    } else duty=slolfo::duties(phase,bipolar);
    pwm_set_gpio_level(PWM_SINE, duty[0]);
    pwm_set_gpio_level(PWM_TRI, duty[1]);
    pwm_set_gpio_level(PWM_SQUARE, duty[2]);
}

void init_leds() {
    uint offset=pio_add_program(led_pio,&ws_program);
    pio_sm_config c=pio_get_default_sm_config();
    sm_config_set_wrap(&c,offset,offset+3);
    sm_config_set_sideset(&c,1,false,false);
    sm_config_set_sideset_pins(&c,LED_PIN);
    sm_config_set_out_shift(&c,false,true,24);
    sm_config_set_fifo_join(&c,PIO_FIFO_JOIN_TX);
    sm_config_set_clkdiv(&c,(float)clock_get_hz(clk_sys)/(800000.0f*(WS_T1+WS_T2+WS_T3)));
    pio_gpio_init(led_pio,LED_PIN); pio_sm_set_consecutive_pindirs(led_pio,led_sm,LED_PIN,1,true);
    pio_sm_init(led_pio,led_sm,offset,&c); pio_sm_set_enabled(led_pio,led_sm,true);
}
using Frame = std::array<Color, MATRIX_CELLS>;

Color dim(Color c, double level) {
    level=std::clamp(level,0.0,1.0);
    return {static_cast<uint8_t>(std::lround(c.r*level)),
            static_cast<uint8_t>(std::lround(c.g*level)),
            static_cast<uint8_t>(std::lround(c.b*level))};
}

std::array<int, MATRIX_CELLS> pie_order() {
    std::array<int, MATRIX_CELLS> order{};
    for (int i=0;i<MATRIX_CELLS;++i) order[i]=i;
    auto angle=[](int i) {
        double a=std::atan2(static_cast<double>(i%8)-3.5,3.5-static_cast<double>(i/8));
        return a<0 ? a+TAU : a;
    };
    std::sort(order.begin(),order.end(),[&](int a,int b) {
        const double aa=angle(a),bb=angle(b);
        if (aa!=bb) return aa<bb;
        return std::hypot(a%8-3.5,a/8-3.5)<std::hypot(b%8-3.5,b/8-3.5);
    });
    return order;
}

uint32_t rgb(Color c) {return (uint32_t(c.r)<<16)|(uint32_t(c.g)<<8)|c.b;}
void pixels(const Frame &frame) {
    if (led_error) return;
    // The Waveshare matrix takes RGB bytes in linear row-major order.
    for (Color color : frame) {
        const uint64_t deadline = time_us_64() + 3000;
        while (pio_sm_is_tx_fifo_full(led_pio, led_sm)) {
            service_controls();
            if (time_us_64() >= deadline) {
                led_error = true;
                pio_sm_set_enabled(led_pio, led_sm, false);
                pio_sm_clear_fifos(led_pio, led_sm);
                gpio_set_function(LED_PIN, GPIO_FUNC_SIO);
                gpio_set_dir(LED_PIN, GPIO_OUT); gpio_put(LED_PIN, 0);
                return;
            }
        }
        pio_sm_put(led_pio,led_sm,rgb(color)<<8u);
    }
    sleep_us(80);
}

void render(uint64_t now) {
    Frame frame{};
    const Color color=UNIT_COLOR[selected_unit];
    if (slolfo::entry_rainbow_visible(glacial_boot.active,now,glacial_entered_us)) {
        frame=slolfo::entry_rainbow_frame<Color>(now);
    } else if (glacial_boot.active && display_view==0 && !mode_hold_preview) {
        frame=glacial_display.frame(glacial_sample,now,bipolar);
    } else if (mode_hold_preview) {
        for (int y=0;y<8;++y) for (int x=0;x<8;++x) {
            if (y<4) frame[y*8+x]={2,8,25};
            else if (bipolar) frame[y*8+x]={25,2,2};
        }
    } else if (display_view==1) {
        for (int u=0;u<4;++u) {
            int bx=(u&1)*4,by=(u/2)*4;
            for (int y=0;y<4;++y) for (int x=0;x<4;++x)
                frame[(by+y)*8+bx+x]=dim(UNIT_COLOR[u],u==selected_unit?1.0:0.10);
        }
    } else if (display_view==2 && selected_unit>=2) {
        const double filled=static_cast<double>(period_us)/(selected_unit==2?DAY_US:MONTH_US);
        for (int i=0;i<64;++i) frame[i]=dim(color,filled-i);
    } else if (display_view==2) {
        static const auto order=pie_order();
        const double filled=std::min(1.0,static_cast<double>(period_us)/MAXIMUM_US[selected_unit])*64.0;
        for (int i=0;i<64;++i) frame[order[i]]=dim(color,filled-i);
    } else if (idle_bear.visible()) {
        frame = idle_bear.frame(now);
    } else {
        const int *path=bipolar?TRIANGLE_PATH_BI:TRIANGLE_PATH_UNI;
        const int count=bipolar?15:14;
        for (int i=0;i<count;++i) frame[path[i]]=dim(color,0.48);
        const int marker=std::min(count-1,static_cast<int>(static_cast<double>(phase_at(now))/4294967296.0*count));
        frame[path[marker]]={28,28,28};
    }
    slolfo::fram_self_test_check(frame,fram_first_pass,storage_error,now-display_boot_us);
    frame[63]=slolfo::storage_indicator(frame[63],storage_error,boot_result,now-display_boot_us);
    pixels(frame);
}

void turn(int dir,uint64_t now) {
    const int u=selected_unit;
    reanchor(now);
    period_us = slolfo::step_period(period_us, dir, MINIMUM_US[u], MAXIMUM_US[u], STEP_US[u]);
    if (glacial_boot.active) glacial_clock.retime(now,period_us);
    display_view=2; view_deadline_us=now+2000000;
}

slolfo::EncoderInput encoder;

bool controls_ready = false;
void service_controls() {
    if (!controls_ready) return;
    const uint64_t now = time_us_64();
    // On the assembled carrier, clockwise rotation must increase the period.
    if (now >= next_sample) {
        next_sample = now + 2000;
        const uint8_t ab = (gpio_get(ENC_B) << 1) | gpio_get(ENC_A);
        const bool pressed = !gpio_get(ENC_PUSH);
        if (ab != encoder.prev || pressed) idle_bear.activity(now);
        const bool was_glacial=glacial_boot.active;
        const bool consumed=glacial_boot.tick(now,pressed);
        if (!was_glacial && glacial_boot.active) {
            glacial_entered_us=now;
            const auto seed=slolfo::glacial_seed([] { return get_rand_32(); });
            glacial_clock.start(seed,now,period_us);
            next_wave=0;
            display_view=0;
        }
        if (consumed) { encoder.prev=ab; encoder.accum=0; }
        else encoder.tick(now, ab, pressed, selected_unit, bipolar, mode_hold_preview,
                     [](uint64_t t) { display_view = 1; view_deadline_us = t + 2000000; }, turn);
    }
    if (now >= next_wave) { next_wave = now + 10000; outputs(phase_at(now),now); }
}
} // namespace

int main() {
    watchdog_hw->scratch[1]=1;
    // rom_chain_image masks interrupts before launching us; CRT startup does not
    // restore PRIMASK. Enable interrupts before USB and timed waits need IRQs.
    restore_interrupts(0);
    tusb_init();
    watchdog_hw->scratch[1]=2;
    stdio_init_all();
    watchdog_hw->scratch[1]=3;
    midi_update.init();
    watchdog_hw->scratch[1]=4;
    for (uint pin: {ENC_A,ENC_B,ENC_PUSH}) {gpio_init(pin); gpio_set_dir(pin,false); gpio_pull_up(pin);}
    glacial_boot.start(time_us_64(),!gpio_get(ENC_PUSH));
    spi_hardware.init();
    watchdog_hw->scratch[1]=5;
    sleep_ms(2); // >0.6ms FRAM power-up recovery at3.3V; actual rail ramp remains a bench gate
    watchdog_hw->scratch[1]=6;
    slolfo::State state;
    spi_bus.budget(150000); // bounded full8KiB boot scan; normal outputs not enabled yet
    if (!fram.probe()) storage_error = true;
    else {
        boot_result = journal.scan(state);
        storage_error = boot_result == slolfo::BootResult::IoError;
        if (!storage_error) {
            const auto test = journal.test_firmware(state,slofo_update::kVersion);
            storage_error = test == slolfo::FramSelfTest::Failed;
            fram_first_pass = test == slolfo::FramSelfTest::Passed;
        }
    }
    period_us = state.period_us; base_phase = state.phase_q32;
    bipolar = state.bipolar; selected_unit = state.selected_unit;
    watchdog_hw->scratch[1]=7;
    init_leds(); init_pwm(); // phase starts only after normal initialization, seeded from saved state
    i2c_init(i2c1, 400000);
    for (uint pin : {IMU_SDA, IMU_SCL}) {
        gpio_set_function(pin, GPIO_FUNC_I2C);
        gpio_pull_up(pin);
    }
    display_boot_us = time_us_64();
    controls_ready = true;
    idle_bear.activity(time_us_64());
    slolfo::Cadence checkpoints(anchor_us);
    uint64_t next_display = 0, next_imu = 0;
    watchdog_hw->scratch[1]=8;
    watchdog_disable();watchdog_hw->scratch[0]=0;
    while (true) {
        midi_update.service([] {
            // Stop CV during firmware transfer. FRAM remains untouched.
            const uint16_t neutral=bipolar?2048:0;
            for(uint pin:{PWM_SINE,PWM_TRI,PWM_SQUARE})pwm_set_gpio_level(pin,neutral);
        });
        if(midi_update.paused()){tight_loop_contents();continue;}
        service_controls();
        uint64_t now = time_us_64();
        // Sole save trigger. UI service during SPI may change globals but cannot
        // mutate this coherent snapshot. No burst catch-up or settings/emergency save.
        if (checkpoints.due(now) && !storage_error) {
            const slolfo::State snapshot{period_us, phase_at(now), bipolar, selected_unit};
            spi_bus.budget(10000);
            if (!journal.append(snapshot)) storage_error = true;
            service_controls();
        }
        now = time_us_64();
        if (now >= next_imu) {
            next_imu = now + 1000;
            service_idle_bear(now);
            now = time_us_64();
        }
        if (display_view != 0 && now >= view_deadline_us) display_view = 0;
        if (now >= next_display) { next_display = now + (glacial_boot.active ? 50000 : 100000); render(now); }
        tight_loop_contents();
    }
}
