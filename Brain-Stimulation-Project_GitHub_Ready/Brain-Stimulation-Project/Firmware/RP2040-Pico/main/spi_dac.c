#include "config.h"
#include "spi_dac.h"
#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/gpio.h"

static void transfer(uint8_t ctrl, uint16_t code) {
    const uint8_t frame[3] = {ctrl, (uint8_t)(code >> 8), (uint8_t)code};
    gpio_put(PIN_SYNC, 0);
    spi_write_blocking(spi0, frame, 3);
    gpio_put(PIN_SYNC, 1);
}

void spi_dac_init(void) {
    gpio_init(PIN_SYNC);
    gpio_set_dir(PIN_SYNC, GPIO_OUT);
    gpio_put(PIN_SYNC, 1);
    spi_init(spi0, SPI_SPEED);
    spi_set_format(spi0, 8, SPI_CPOL_0, SPI_CPHA_1, SPI_MSB_FIRST);
    gpio_set_function(PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);
    spi_dac_powerdown();
}

void spi_dac_powerdown(void) { transfer(0x01u, DAC_MID); }

#if BENCH_DAC_OUTPUT
void spi_dac_write_bench(uint16_t code) { transfer(0x00u, code); }
#endif
