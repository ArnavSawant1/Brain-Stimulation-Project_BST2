#pragma once
#include <stdint.h>
// Pico physical pins: GP4=6, GP5=7, GP17=22, GP18=24, GP19=25.
#define PIN_SDA 4u               // CH1_SDA, I2C0, via ISO1642
#define PIN_SCL 5u               // CH1_SCL, I2C0, via ISO1642
#define PIN_SYNC 17u             // CH1_DAC_CS, AD5063 /SYNC pin 9
#define PIN_SCK 18u              // CH1_DAC_SCLK, AD5063 SCLK pin 10
#define PIN_MOSI 19u             // CH1_DAC_MOSI, AD5063 DIN pin 1
#define I2C_SPEED 100000u        // 3.3k pullups appear on daughter-side schematic
#define I2C_SLAVE_ADDRESS 0x51u  // STRAPS GP26/27/28 NOT CONNECTED on latest PCB
// Channel identification LED: 1 = blink, 0 = always off.
#define ENABLE_CHANNEL_LED 1
#define SPI_SPEED 20000000u
#define SAMPLE_HZ 250000u
#define FREQ_MIN_MHZ 500000u
#define FREQ_MAX_MHZ 30000000u
#define REQUEST_MAX_UA 5000u
#define DAC_MID 32768u
/* Nominal model: DAC reference 2.500 V, Vref_h 1.250 V, R5=412 ohm.
 * 5mA peak requires DAC 0.220..2.280 V (82.4% of full DAC span).
 * This is command scaling only, NOT a measurement or safety limit. */
#define DAC_FULL_SCALE_MV 2500u
#define DAC_MID_MV 1250u
#define HOWLAND_RS_OHMS 412u
#define NOMINAL_5MA_DAC_SPAN_MV 2060u

#define BENCH_DAC_OUTPUT 1 /* BENCH ONLY: disconnect high-voltage Howland stage during initial validation */
#define SIM_HEARTBEAT_TIMEOUT_MS 1000u
