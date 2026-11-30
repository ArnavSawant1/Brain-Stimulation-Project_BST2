#pragma once
#include <stdint.h>
// Pico W physical pins: GP4=6, GP5=7, GP17=22, GP18=24, GP19=25.
#define PIN_SDA 4u               // CH1_SDA, I2C0, via ISO1642
#define PIN_SCL 5u               // CH1_SCL, I2C0, via ISO1642
#define PIN_SYNC 17u             // CH1_DAC_CS, AD5063 /SYNC pin 9
#define PIN_SCK 18u              // CH1_DAC_SCLK, AD5063 SCLK pin 10
#define PIN_MOSI 19u             // CH1_DAC_MOSI, AD5063 DIN pin 1
#define I2C_SPEED 100000u        // 3.3k pullups appear on daughter-side schematic
#define I2C_SLAVE_ADDRESS 0x50u  // STRAPS GP26/27/28 NOT CONNECTED on latest PCB
#define SPI_SPEED 20000000u
#define SAMPLE_HZ 250000u
#define FREQ_MIN_MHZ 500u
#define FREQ_MAX_MHZ 30000000u
#define REQUEST_MAX_UA 5000u
#define DAC_MID 32768u

#define BENCH_DAC_OUTPUT 0
#define SIM_HEARTBEAT_TIMEOUT_MS 1000u
