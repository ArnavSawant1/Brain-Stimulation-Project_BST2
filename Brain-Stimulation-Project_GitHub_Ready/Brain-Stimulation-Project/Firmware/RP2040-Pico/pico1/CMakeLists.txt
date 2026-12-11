# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13)
set(PICO_BOARD pico CACHE STRING "Board type")
include(pico_sdk_import.cmake)
project(pico_ad5063_boardrev C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()

add_executable(brainstim_ch1
    main.c 
    spi_dac.c 
    dds_tables.c 
    i2c_slave.c
)

target_link_libraries(brainstim_ch1
    pico_stdlib
    pico_i2c_slave
    hardware_spi
    hardware_gpio
    hardware_i2c
    hardware_watchdog
    pico_multicore
)

pico_enable_stdio_usb(brainstim_ch1 1)
pico_enable_stdio_uart(brainstim_ch1 0)
pico_add_extra_outputs(brainstim_ch1)
