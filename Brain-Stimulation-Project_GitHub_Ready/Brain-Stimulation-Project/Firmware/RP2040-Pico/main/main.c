#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/time.h"
#include "hardware/watchdog.h"
#include "hardware/sync.h"
#include "config.h"
#include "dds_state.h"
#include "dds_math.h"
#include "i2c_slave.h"
#include "spi_dac.h"

volatile uint32_t g_frequency_mhz = 1000000u;
volatile uint16_t g_amplitude_ua = 0u;
volatile uint8_t g_waveform = WAVE_SINE;
volatile bool g_enable = false;
volatile uint32_t g_last_cmd_ms = 0u;
volatile uint8_t g_fault = FAULT_LOCKED;

#define Q48_MASK ((1ULL << 48) - 1ULL)
#define Q48_TO_LUT_SHIFT (48 - 12)

static repeating_timer_t sample_timer;
static volatile uint64_t step_per_us_q48 = 0;
static volatile uint32_t gain_q16 = 0;
static volatile uint64_t phase_q48 = 0;
static volatile uint16_t latest_code = MID_CODE;
static volatile uint32_t sample_count = 0;
static volatile uint32_t late_count = 0;
static volatile uint32_t max_interval_us = 0;
static volatile uint32_t previous_sample_us = 0;
static bool sample_timer_ok;

static bool sample_tick(repeating_timer_t *t) {
    (void)t;
    uint32_t now = time_us_32();
    uint32_t dt = now - previous_sample_us;
    previous_sample_us = now;
    if (dt > (1000000u / SAMPLE_HZ + 1u)) late_count++;
    if (dt > max_interval_us) max_interval_us = dt;

    phase_q48 = (phase_q48 + step_per_us_q48 * (uint64_t)dt) & Q48_MASK;
    uint8_t w = g_waveform;
    if (w >= WAVE_TYPE_COUNT) w = WAVE_SINE;
    uint16_t lut = lut_table[w][(uint32_t)(phase_q48 >> Q48_TO_LUT_SHIFT)];
    latest_code = centered_code(lut, gain_q16);
    sample_count++;
    return true;
}

int main(void) {
    stdio_init_all();
    spi_dac_init();
    app_i2c_slave_init();
    g_last_cmd_ms = to_ms_since_boot(get_absolute_time());
    watchdog_enable(500u, true);

    envelope_t envelope = {0};
    uint64_t last_envelope_us = time_us_64();
    uint32_t last_pd_ms = 0, last_print_ms = 0;
    uint32_t previous_frequency = UINT32_MAX;

    /* Negative period schedules from preceding deadline to reduce drift. */
    previous_sample_us = time_us_32();
    sample_timer_ok = add_repeating_timer_us(-((int64_t)1000000u / SAMPLE_HZ),
                                               sample_tick, NULL, &sample_timer);
    if (!sample_timer_ok) puts("ERROR: hardware-alarm timer could not start");

    while (true) {
        uint32_t now_ms = to_ms_since_boot(get_absolute_time());
        uint64_t now_us = time_us_64();
        bool expired = (uint32_t)(now_ms - g_last_cmd_ms) > SIM_HEARTBEAT_TIMEOUT_MS;
        if (expired) g_enable = false;

        if (g_frequency_mhz != previous_frequency) {
            previous_frequency = g_frequency_mhz;
            /* round(2^48 * f_mHz / 1e9), using 281475 ~= 2^48/1e9.
             * Relative error < 1e-7; avoids 128-bit intermediate and IRQ division. */
            uint64_t new_step = (uint64_t)previous_frequency * 281475ULL;
            uint32_t irq = save_and_disable_interrupts();
            step_per_us_q48 = new_step;
            restore_interrupts(irq);
        }

        if (now_us - last_envelope_us >= 1000u) {
            uint64_t delta = now_us - last_envelope_us;
            last_envelope_us = now_us;
            envelope_step(&envelope, (g_enable && !expired) ? g_amplitude_ua : 0u,
                          (uint32_t)(delta > 100000u ? 100000u : delta));
            uint32_t new_gain = envelope_gain(&envelope);
            uint32_t irq = save_and_disable_interrupts();
            gain_q16 = new_gain;
            restore_interrupts(irq);
        }

        /* Status 0x01 is ALWAYS output locked. Timer/rate faults are diagnostic. */
        g_fault = FAULT_LOCKED | (expired ? FAULT_TIMEOUT : 0u) |
                  (!sample_timer_ok ? 0x08u : 0u) |
                  (g_frequency_mhz > 10000000u ? FAULT_UNVERIFIED_FREQ : 0u);

        if ((uint32_t)(now_ms - last_pd_ms) >= 100u) {
            last_pd_ms = now_ms;
            spi_dac_powerdown();
        }
        if ((uint32_t)(now_ms - last_print_ms) >= 1000u) {
            last_print_ms = now_ms;
            uint32_t count, missed, interval;
            uint16_t code;
            uint32_t irq = save_and_disable_interrupts();
            count = sample_count; sample_count = 0;
            missed = late_count; late_count = 0;
            interval = max_interval_us; max_interval_us = 0;
            code = latest_code;
            restore_interrupts(irq);
            printf("Pico 0x%02X SIM=%u f=%.3fHz wave=%u req_amp=%uuA code=%u ticks/s=%lu late=%lu max_dt_us=%lu fault=0x%02X DAC=LOCKED\n",
                   (unsigned)app_i2c_slave_address(), (unsigned)g_enable,
                   (double)g_frequency_mhz/1000.0, (unsigned)g_waveform,
                   (unsigned)g_amplitude_ua, (unsigned)code,
                   (unsigned long)count, (unsigned long)missed,
                   (unsigned long)interval, (unsigned)g_fault);
        }
        watchdog_update();
        tight_loop_contents();
    }
}
