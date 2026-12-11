#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/time.h"
#include "pico/multicore.h"
#include "hardware/watchdog.h"
#include "hardware/sync.h"
#include "config.h"
#include "dds_state.h"
#include "dds_math.h"
#include "i2c_slave.h"
#include "spi_dac.h"
#include "hardware/gpio.h"

/* BENCH SIGNAL SOURCE ONLY. NO CURRENT FEEDBACK OR PATIENT SAFETY FEATURES.
 * GP17/18/19 -> AD5063, other hardware must remain DISCONNECTED
 * until low-voltage DAC and timing verification is complete.
 */
volatile uint32_t g_frequency_mhz = 1000000u; // 1 kHz initial
volatile uint16_t g_amplitude_ua = 0u;
volatile uint8_t g_waveform = WAVE_SINE;
volatile bool g_enable = false;
volatile uint32_t g_last_cmd_ms = 0u;
volatile uint8_t g_fault = 0u;

static volatile uint32_t sample_phase_step = 0;
static volatile uint32_t gain_q16 = 0;
static volatile bool output_permitted = false;
static volatile bool timing_fault = false;
static volatile uint32_t sample_count = 0;
static volatile uint32_t missed_deadlines = 0;
static volatile uint16_t latest_code = DAC_MID;

/* Core 1 owns SPI. Core 0 owns I2C and current-command envelope.
 * Fixed interval 4 us. At 30 kHz this gives ~8.33 samples per cycle.
 * The loop is not a hardware-timed DMA engine; measure jitter on a scope.
 */
static void core1_sample_loop(void) {
    uint32_t phase = 0;
    uint32_t next = time_us_32();
    bool was_active = false;
    for (;;) {
        if (!output_permitted || timing_fault) {
            if (was_active) {
                spi_dac_powerdown();
                was_active = false;
                phase = 0;
            }
            next = time_us_32();
            tight_loop_contents();
            continue;
        }
        uint32_t now = time_us_32();
        if ((int32_t)(now - next) < 0) continue;
        /* If software misses multiple slots, latch a fault instead of
         * silently changing the nominal waveform frequency. */
        if ((int32_t)(now - next) > 8) {
            missed_deadlines++;
            timing_fault = true;
            continue;
        }
        next += (1000000u / SAMPLE_HZ);
        phase += sample_phase_step;
        uint8_t w = g_waveform;
        if (w >= WAVE_TYPE_COUNT) w = WAVE_SINE;
        uint16_t lut = lut_table[w][phase >> LUT_SHIFT];
        uint16_t code = centered_code(lut, gain_q16);
        spi_dac_write_bench(code);
        was_active = true;
        latest_code = code;
        sample_count++;
    }
}

/* Channel identification only; does not indicate output or safety status. */
static void update_channel_led(uint32_t now_ms) {
#if ENABLE_CHANNEL_LED
    static bool previous_led = false;
    const uint32_t address = I2C_SLAVE_ADDRESS;
    const uint32_t channel = (address >= 0x50u && address <= 0x53u)
                             ? address - 0x50u + 1u : 0u;
    const uint32_t cycle_ms = now_ms % 3000u;
    const bool led_on = (cycle_ms < channel * 400u) &&
                        (cycle_ms % 400u < 200u);
    if (led_on != previous_led) {
        gpio_put(PICO_DEFAULT_LED_PIN, led_on);
        previous_led = led_on;
    }
#else
    (void)now_ms;
#endif
}

int main(void) {
    stdio_init_all();

    // Original RP2040 Pico: onboard LED is GPIO25.
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_put(PICO_DEFAULT_LED_PIN, 0);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    
    spi_dac_init();
    app_i2c_slave_init();
    g_last_cmd_ms = to_ms_since_boot(get_absolute_time());
    watchdog_enable(500u, true);

    sample_phase_step = phase_inc(g_frequency_mhz);
    multicore_launch_core1(core1_sample_loop);

    envelope_t envelope = {0};
    uint64_t last_envelope_us = time_us_64();
    uint32_t last_print_ms = 0;
    uint32_t previous_frequency = UINT32_MAX;

    while (true) {
        uint32_t now_ms = to_ms_since_boot(get_absolute_time());
        uint64_t now_us = time_us_64();
        bool expired = (uint32_t)(now_ms - g_last_cmd_ms) > SIM_HEARTBEAT_TIMEOUT_MS;
        if (expired) g_enable = false;

        uint32_t f = g_frequency_mhz;
        if (f < FREQ_MIN_MHZ || f > FREQ_MAX_MHZ) {
            g_enable = false;
        }
        if (f != previous_frequency) {
            previous_frequency = f;
            sample_phase_step = phase_inc(f);
        }

        if (now_us - last_envelope_us >= 1000u) {
            uint64_t delta = now_us - last_envelope_us;
            last_envelope_us = now_us;
            if (!g_enable || expired || timing_fault) {
                envelope.amplitude_q16 = 0u; // immediate stop
            } else {
                envelope_step(&envelope, g_amplitude_ua,
                              (uint32_t)(delta > 100000u ? 100000u : delta));
            }
            gain_q16 = envelope_gain(&envelope);
        }
        output_permitted = g_enable && !expired && !timing_fault &&
                           f >= FREQ_MIN_MHZ && f <= FREQ_MAX_MHZ;
        g_fault = (expired ? FAULT_TIMEOUT : 0u) |
                  (timing_fault ? FAULT_SAMPLE_TIMING : 0u);

        if ((uint32_t)(now_ms - last_print_ms) >= 1000u) {
            last_print_ms = now_ms;
            printf("Pico 0x%02X BENCH active=%u f=%.1fHz wave=%u req=%uuA code=%u writes=%lu late=%lu fault=0x%02X\n",
                   (unsigned)app_i2c_slave_address(), (unsigned)output_permitted,
                   (double)f / 1000.0, (unsigned)g_waveform,
                   (unsigned)g_amplitude_ua, (unsigned)latest_code,
                   (unsigned long)sample_count, (unsigned long)missed_deadlines,
                   (unsigned)g_fault);
            sample_count = 0;
        }
        watchdog_update();
        update_channel_led(now_ms);
        tight_loop_contents();
    }
}
