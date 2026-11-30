#include "dds_bus.h"
#include "driver/i2c_master.h"
#include <string.h>

#define CMD_FREQ    0x01
#define CMD_WAVE    0x02
#define CMD_AMP     0x03
#define CMD_SIM_ENABLE 0x04
#define CMD_STATUS  0x06
#define TIMEOUT_MS  80

static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t devices[DDS_CHANNELS];
static bool found[DDS_CHANNELS];

static bool valid(int ch) { return ch>=0 && ch<DDS_CHANNELS; }
static esp_err_t send_cmd(int ch, const uint8_t *buf, size_t n) {
    if (!valid(ch)) return ESP_ERR_INVALID_ARG;
    if (!found[ch]) return ESP_ERR_NOT_FOUND;
    return i2c_master_transmit(devices[ch], buf, n, TIMEOUT_MS);
}

esp_err_t dds_bus_init(void) {
    i2c_master_bus_config_t cfg={
        .i2c_port=I2C_NUM_0, .sda_io_num=ESP_SDA_GPIO,
        .scl_io_num=ESP_SCL_GPIO, .clk_source=I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt=7, .flags.enable_internal_pullup=false
    };
    esp_err_t ret=i2c_new_master_bus(&cfg, &bus);
    if(ret!=ESP_OK) return ret;
    for(int i=0;i<DDS_CHANNELS;i++) {
        i2c_device_config_t d={.dev_addr_length=I2C_ADDR_BIT_LEN_7,
            .device_address=DDS_BASE_ADDRESS+i, .scl_speed_hz=DDS_I2C_HZ};
        ret=i2c_master_bus_add_device(bus,&d,&devices[i]);
        if(ret!=ESP_OK) return ret;
        found[i]=false;
    }
    for(int i=0;i<DDS_CHANNELS;i++) dds_refresh(i);
    return ESP_OK;
}
bool dds_present(int ch) { return valid(ch) && found[ch]; }
esp_err_t dds_refresh(int ch) {
    if (!valid(ch) || !bus) return ESP_ERR_INVALID_ARG;
    esp_err_t rc=i2c_master_probe(bus,DDS_BASE_ADDRESS+ch,TIMEOUT_MS);
    found[ch]=(rc==ESP_OK);
    return rc;
}
esp_err_t dds_read_status(int ch, dds_status_t *out) {
    if(!out || !valid(ch)) return ESP_ERR_INVALID_ARG;
    if(!found[ch]) return ESP_ERR_NOT_FOUND;
    uint8_t command=CMD_STATUS, b[9]={0};
    esp_err_t rc=i2c_master_transmit_receive(devices[ch],&command,1,b,9,TIMEOUT_MS);
    if(rc!=ESP_OK) return rc;
    out->frequency_mHz=(uint32_t)b[0] | ((uint32_t)b[1]<<8) |
       ((uint32_t)b[2]<<16) | ((uint32_t)b[3]<<24);
    out->amplitude_uA=(uint16_t)b[4] | ((uint16_t)b[5]<<8);
    out->waveform=b[6]; out->enabled=b[7]!=0; out->fault=b[8];
    return ESP_OK;
}
/* Fail closed if slave status cannot be read or reports output ON/fault.
 * Parameters are configuration, never permission to activate outputs. */
static esp_err_t require_inactive(int ch) {
    dds_status_t st;
    esp_err_t rc=dds_read_status(ch,&st);
    if(rc!=ESP_OK) return rc;
    /* Fault bit 0x01=output intentionally locked, 0x02=idle timeout.
       Neither represents a DAC-output fault in this digital-only test.
       Unknown fault bits and simulated-on state still reject edits. */
    if(st.enabled || (st.fault & ~(uint8_t)0x03u)) return ESP_ERR_INVALID_STATE;
    return ESP_OK;
}
esp_err_t dds_set_frequency(int ch, uint32_t mhz) {
    if(mhz<500 || mhz>30000000UL) return ESP_ERR_INVALID_ARG;
    esp_err_t rc=require_inactive(ch); if(rc!=ESP_OK) return rc;
    uint8_t b[]={CMD_FREQ,(uint8_t)mhz,(uint8_t)(mhz>>8),
        (uint8_t)(mhz>>16),(uint8_t)(mhz>>24)};
    return send_cmd(ch,b,sizeof(b));
}
esp_err_t dds_set_amplitude(int ch, uint16_t ua) {
    if(ua>5000) return ESP_ERR_INVALID_ARG;
    esp_err_t rc=require_inactive(ch); if(rc!=ESP_OK) return rc;
    uint8_t b[]={CMD_AMP,(uint8_t)ua,(uint8_t)(ua>>8)};
    return send_cmd(ch,b,sizeof(b));
}
esp_err_t dds_set_waveform(int ch, dds_wave_t waveform) {
    if(waveform<DDS_SINE || waveform>DDS_TRIANGLE) return ESP_ERR_INVALID_ARG;
    esp_err_t rc=require_inactive(ch); if(rc!=ESP_OK) return rc;
    uint8_t b[]={CMD_WAVE,(uint8_t)waveform};
    return send_cmd(ch,b,sizeof(b));
}

/* This only toggles DDS simulation on the Pico RAM. DAC stays high-Z. */
esp_err_t dds_set_sim_enable(int ch, bool requested) {
    if (!valid(ch)) return ESP_ERR_INVALID_ARG;
    /* OFF can be sent even if the status read fails. */
    if (requested) {
        esp_err_t rc = require_inactive(ch);
        if (rc != ESP_OK) return rc;
    }
    uint8_t packet[] = {CMD_SIM_ENABLE, requested ? 1u : 0u};
    return send_cmd(ch, packet, sizeof(packet));
}

/* Digital simulation heartbeat. Does not enable any physical output. */
esp_err_t dds_send_sim_heartbeat(int ch) {
    const uint8_t packet[] = {0x07};
    return send_cmd(ch, packet, sizeof(packet));
}
