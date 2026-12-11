#pragma once
#include <stdint.h>
#include "config.h"
#define MID_CODE DAC_MID

#define Q16_ONE 65536u
static inline uint32_t phase_step_mhz(uint32_t mhz,uint32_t rate) {
    return rate ? (uint32_t)(((uint64_t)mhz<<32)/(1000ull*rate)) : 0u;
}

static inline uint32_t requested_gain(uint16_t ua) {
    if(ua >= REQUEST_MAX_UA){
        return (uint32_t)(((uint64_t)NOMINAL_5MA_DAC_SPAN_MV * Q16_ONE) / DAC_FULL_SCALE_MV);
    }
    return (uint32_t)(((uint64_t)ua * NOMINAL_5MA_DAC_SPAN_MV * Q16_ONE) /
                      ((uint64_t)REQUEST_MAX_UA * DAC_FULL_SCALE_MV));
}

static inline uint16_t centered_code(uint16_t lut,uint32_t gain) {
    if(gain>Q16_ONE){
        gain = Q16_ONE;
    }

    int64_t n = (int32_t)lut - (int32_t)MID_CODE;
    int64_t code = MID_CODE + (n*(int64_t)gain) / (int64_t)Q16_ONE;
    if(code < 0){
        code = 0;
    }

    if(code > 65535){
        code = 65535;
    }

    return (uint16_t)code;
}

typedef struct {uint64_t amplitude_q16;} envelope_t;
static inline void envelope_step(envelope_t *e,uint16_t target_ua,uint32_t dt_us){
    if(target_ua > REQUEST_MAX_UA){
        target_ua = REQUEST_MAX_UA;
    }

    if(dt_us > 100000u){
        dt_us = 100000u;
    }

    uint64_t target = (uint64_t)target_ua << 16;
    uint64_t step = ((uint64_t)100u * dt_us * Q16_ONE) / 1000000ull;

    if(e->amplitude_q16 < target){
        uint64_t remaining = target-e->amplitude_q16;
        e->amplitude_q16 += (step < remaining) ? step : remaining;
    }else{
        uint64_t remaining = e->amplitude_q16-target;
        e->amplitude_q16 -= (step < remaining) ? step : remaining;
    }
}

static inline uint32_t envelope_gain(const envelope_t *e){
    return (uint32_t)((e->amplitude_q16 * NOMINAL_5MA_DAC_SPAN_MV) /
                      ((uint64_t)REQUEST_MAX_UA * DAC_FULL_SCALE_MV));
}
