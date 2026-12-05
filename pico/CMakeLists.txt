cmake_minimum_required(VERSION 3.16)

# Pull in SDK (must be before project)
include(cmake/pico_sdk_import.cmake)

project(tony)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 11)

# Default value used when not provided via cmake-variants.yaml
if(NOT DEFINED TONY_MODEL)
    set(TONY_MODEL "SANTA_ANA" CACHE STRING "Target Tony model")
endif()

message("Target Tony model is ${TONY_MODEL}")
add_definitions(-DTONY_MODEL_${TONY_MODEL}=1)

pico_sdk_init()

add_compile_options(-Wall -Wextra -Wnull-dereference -Wno-unused-parameter -Wno-unused-function)

add_executable(tony
    main.c
    hw_config.c
)
pico_set_binary_type(tony copy_to_ram)
pico_set_linker_script(tony ${CMAKE_CURRENT_SOURCE_DIR}/memmap_copy_to_ram_custom.ld)

pico_generate_pio_header(tony
    ${CMAKE_CURRENT_SOURCE_DIR}/vga.pio)

add_subdirectory(lib/no-OS-FatFS/src)
file(GLOB TEXTFONT_SRC_FILES textfont/*.c)

# Common source file
target_sources(tony PUBLIC
    main.c
    buffers.c
    colors.c
    config.c
    render.c
    render_lores.c
    render_testpat.c
    render_text.c
    vga.c
    ${TEXTFONT_SRC_FILES}
    tony_io.c
    tony.c
    monitor.c
    picker.c
    file_handler.c
    note_table.c
    display.c
    engine.c
    player.c
    direct.c
    serial.c
    karaoke.c
    song_sanity.c
    usb_descriptors.c
    msc_callback.c
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/no-OS-FatFS/src/sd_driver/sd_card.c
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/no-OS-FatFS/src/sd_driver/SPI/sd_spi.c
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/no-OS-FatFS/src/ff15/source/ff.c
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/no-OS-FatFS/src/ff15/source/ffunicode.c
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/no-OS-FatFS/src/src/f_util.c
)

# Switching source files (drivers, etc.) for each board model
if(TONY_MODEL STREQUAL "SANTA_ANA")
    target_sources(tony PUBLIC
        PSG_driver.c
    )
elseif(TONY_MODEL STREQUAL "DENVER")
    # Add the driver for Denver here
    # target_sources(tony PUBLIC
    #     denver_driver.c
    # )
endif()

target_include_directories(tony PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/no-OS-FatFS/src
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/no-OS-FatFS/src/include
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/no-OS-FatFS/src/sd_driver
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/no-OS-FatFS/src/ff15/source
 )
target_include_directories(tony PRIVATE ${CMAKE_CURRENT_LIST_DIR}) # tusb_config.h
target_link_libraries(tony PUBLIC
    pico_multicore
    pico_stdlib
    tinyusb_device
    tinyusb_board
    hardware_dma
    hardware_flash
    hardware_pio
    hardware_spi
    hardware_adc
    no-OS-FatFS-SD-SDIO-SPI-RPi-Pico
)
target_link_options(tony PRIVATE
    "LINKER:--print-memory-usage"
)

pico_enable_stdio_usb(tony 0)
pico_enable_stdio_uart(tony 0)
pico_add_extra_outputs(tony)