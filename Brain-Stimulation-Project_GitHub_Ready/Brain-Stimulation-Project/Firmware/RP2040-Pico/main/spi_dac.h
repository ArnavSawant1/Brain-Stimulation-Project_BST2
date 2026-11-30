#pragma once
#include <stdint.h>
void spi_dac_init(void);
void spi_dac_powerdown(void);
#if BENCH_DAC_OUTPUT
void spi_dac_write_bench(uint16_t code);
#endif
