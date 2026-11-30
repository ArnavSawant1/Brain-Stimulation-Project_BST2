#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "board_config.h"

typedef enum { DDS_SINE=0, DDS_SQUARE=1, DDS_TRIANGLE=2 } dds_wave_t;
typedef struct {
    uint32_t frequency_mHz;
    uint16_t amplitude_uA;
    uint8_t waveform;
    bool enabled;
    uint8_t fault;
} dds_status_t;

esp_err_t dds_bus_init(void);
bool dds_present(int channel);
esp_err_t dds_refresh(int channel);
esp_err_t dds_read_status(int channel, dds_status_t *result);
esp_err_t dds_set_frequency(int channel, uint32_t frequency_mHz);
esp_err_t dds_set_amplitude(int channel, uint16_t amplitude_uA);
esp_err_t dds_set_waveform(int channel, dds_wave_t waveform);

esp_err_t dds_set_sim_enable(int channel, bool requested);

esp_err_t dds_send_sim_heartbeat(int channel);
