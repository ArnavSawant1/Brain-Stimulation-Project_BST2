#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "dds_tables.h"
#include "config.h"
extern volatile uint32_t g_frequency_mhz;
extern volatile uint16_t g_amplitude_ua;
extern volatile uint8_t g_waveform;
extern volatile bool g_enable;
extern volatile uint32_t g_last_cmd_ms;
extern volatile uint8_t g_fault;
#define FAULT_LOCKED 1u /* legacy bit: intentionally unused in bench version */
#define FAULT_SAMPLE_TIMING 8u
#define FAULT_TIMEOUT 2u
#define FAULT_UNVERIFIED_FREQ 4u
static inline uint32_t phase_inc(uint32_t mhz) {
    return (uint32_t)(((uint64_t)mhz << 32) / (1000ull*SAMPLE_HZ));
}
