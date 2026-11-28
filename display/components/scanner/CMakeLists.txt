# The widscan58 scanner (firmware/src) as a component of the NiceMCU C5
# 2.8IPS display image: the board is a complete widscan58, so the display
# runs the scanner itself instead of talking to a second C5 over UART.
# firmware/src/proto/link.c and main.c stay out: display/src/local_host.c
# implements the link API on the display's parser, and the display's
# main.c boots the board. GPL-3.0-or-later.
set(FW "${CMAKE_CURRENT_LIST_DIR}/../../../firmware/src")
set(sources
    "${FW}/gpio_out.c"
    "${FW}/status_led.c"
    "${FW}/proto/commands.c"
    "${FW}/proto/rh.c"
    "${FW}/scan/profile.c"
    "${FW}/scan/planner.c"
    "${FW}/scan/metrics.c"
    "${FW}/scan/lap.c"
    "${FW}/scan/scanner.c"
    "${FW}/dsp/psd.c"
    "${FW}/dsp/fft_eval.c"
    "${FW}/radio/c5/radio_c5.c"
    "${FW}/radio/c5/recal_c5.c")
set(includes "${FW}" "${FW}/radio" "${FW}/radio/c5" "${FW}/dsp" "${FW}/scan" "${FW}/proto")

idf_component_register(SRCS ${sources}
    INCLUDE_DIRS ${includes}
    REQUIRES esp_app_format esp_driver_gpio esp_driver_rmt esp_wifi esp_phy esp_timer esp_hw_support
             nvs_flash esp_rom espressif__esp-dsp)

# The scanner's INFO shows this. firmware/ sets it from git describe; the
# display's INFO shows the display version, which is this build.
execute_process(COMMAND git describe --tags --always --dirty
    WORKING_DIRECTORY ${FW}/../..
    OUTPUT_VARIABLE FW_VER OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT FW_VER)
    set(FW_VER "display")
endif()
set_source_files_properties("${FW}/proto/commands.c" PROPERTIES
    COMPILE_DEFINITIONS "FW_COMMIT_DATE=\"${FW_VER}\"")

# The capture SRAM aperture (0x40820000..0x40840000) must never hold
# static data (firmware/src/radio/c5/sram_guard.ld).
target_link_options(${COMPONENT_LIB} INTERFACE
    "-T${FW}/radio/c5/sram_guard.ld"
    "-Wl,--wrap=phy_chip_set_chan_ana" # rx_recalibrate inside the PHY's setup
    "-Wl,--wrap=ets_delay_us"
    "-Wl,--wrap=phy_wifi_set_tx_gain_new"
    "-Wl,--wrap=phy_set_rx_gain_cal_dc"
    "-Wl,--wrap=phy_write_gain_mem")
# No hot_iram.lf here: this image also carries the display's IRAM_ATTR
# code, and the C5's IRAM is full (firmware/ maps the scan loop's library
# and PLL-retune code into it). The scan loop's own functions are still
# IRAM_ATTR; the library calls run from flash, a little slower.
