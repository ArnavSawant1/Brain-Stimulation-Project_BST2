#include "i2c_slave.h"
#include "dds_state.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"
#include "pico/i2c_slave.h"
#include "pico/stdlib.h"

static uint8_t address;
static uint8_t rx[16],tx[9];
static unsigned rx_count = 0, tx_count = 0;

static uint32_t read32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}

static uint16_t read16(const uint8_t *p){  
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8); 
}

static uint32_t limit_freq(uint32_t f) { 
    return (f < FREQ_MIN_MHZ) ? FREQ_MIN_MHZ : ((f > FREQ_MAX_MHZ) ?FREQ_MAX_MHZ : f); 
}

static uint16_t limit_amp(uint16_t a) { 
    return (a > REQUEST_MAX_UA) ? REQUEST_MAX_UA : a; 
}

static void make_status(void) {
    uint32_t f = g_frequency_mhz; 
    uint16_t a = g_amplitude_ua;
    tx[0] = (uint8_t)f;
    tx[1] = (uint8_t)(f >> 8);
    tx[2] = (uint8_t)(f >> 16);
    tx[3] = (uint8_t)(f >> 24);
    tx[4] = (uint8_t)a;
    tx[5] = (uint8_t)(a >> 8);
    tx[6] = g_waveform;
    tx[7] = g_enable ? 1 : 0; 
    tx[8] = g_fault; 
    tx_count = 0;
}

static void apply(void) {
    if(!rx_count) return;

    switch(rx[0]) {
    case 0x01:
        if(rx_count != 5) return;
        g_frequency_mhz = limit_freq(read32(&rx[1])); 
        break;

    case 0x02:
        if(rx_count != 2 || rx[1] >= WAVE_TYPE_COUNT) return;
        g_waveform = rx[1]; 
        break;

    case 0x03:
        if(rx_count != 3) return;
        g_amplitude_ua = limit_amp(read16(&rx[1])); 
        break;

    case 0x04:
        if(rx_count != 2 || rx[1] > 1) return;
        g_enable = (rx[1] != 0); 
        break;

    case 0x05:
        if(rx_count != 9 || rx[7] >= WAVE_TYPE_COUNT || rx[8] > 1) return;
        g_frequency_mhz = limit_freq(read32(&rx[1]));
        g_amplitude_ua = limit_amp(read16(&rx[5]));
        g_waveform = rx[7]; 
        g_enable = (rx[8] != 0); 
        break;

    case 0x07:  // simulation keepalive: no enable side effect
        if (rx_count != 1) return;
        break;

    case 0xff:
        if(rx_count != 1) return;
        g_frequency_mhz = 1000000; 
        g_amplitude_ua = 0;
        g_waveform = WAVE_SINE; 
        g_enable = false; 
        break;

    default: return;
    }

    g_last_cmd_ms = to_ms_since_boot(get_absolute_time());
}
static void handler(i2c_inst_t *port, i2c_slave_event_t event) {
    switch(event) {
    case I2C_SLAVE_RECEIVE: {
        uint8_t c = i2c_read_byte_raw(port);

        if((rx_count == 0) && (c == 0x06)) {
            make_status();
        }

        if(rx_count < sizeof(rx)) {
            rx[rx_count] = c;
        }

        if(rx_count < 256) {
            rx_count++;
        }

        break;
    }

    case I2C_SLAVE_REQUEST:
        i2c_write_byte_raw(port, rx_count && (rx[0] == 0x06) && (tx_count < 9) ? tx[tx_count++] : 0xff);
        break;

    case I2C_SLAVE_FINISH:
        if(rx_count && rx_count <= sizeof(rx) && rx[0] != 0x06) apply();
        rx_count = 0; 
        tx_count = 0; 
        break;

    default: 
        break;
    }
}
uint8_t app_i2c_slave_address(void) { 
    return address; 
}

void app_i2c_slave_init(void) {
    address = I2C_SLAVE_ADDRESS;
    gpio_set_function(PIN_SDA,GPIO_FUNC_I2C);
    gpio_set_function(PIN_SCL,GPIO_FUNC_I2C);
    gpio_disable_pulls(PIN_SDA);
    gpio_disable_pulls(PIN_SCL);
    i2c_init(i2c0,I2C_SPEED);
    i2c_slave_init(i2c0,address,handler);
}
