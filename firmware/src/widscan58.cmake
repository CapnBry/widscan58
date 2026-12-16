# The scanner's build recipe, shared by this directory's component (the
# widscan58 image) and display/components/scanner (the display boards that
# run the scanner in their own image). It sets, for the target:
#   WIDSCAN58_SOURCES           everything but main.c and the serial link
#                               transport (proto/link_serial.c)
#   WIDSCAN58_INCLUDE_DIRS      the public headers (include/)
#   WIDSCAN58_PRIV_INCLUDE_DIRS the rest
#   WIDSCAN58_REQUIRES          the IDF components those sources use
#   WIDSCAN58_LDFRAGMENTS       the scan loop's library code in IRAM (C5)
# and defines widscan58_link_options(), to call after idf_component_register.
# Paths are absolute. GPL-3.0-or-later.
set(WIDSCAN58_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(WIDSCAN58_SOURCES
    "${WIDSCAN58_DIR}/boot.c"
    "${WIDSCAN58_DIR}/gpio_out.c"
    "${WIDSCAN58_DIR}/status_led.c"
    "${WIDSCAN58_DIR}/proto/link.c"
    "${WIDSCAN58_DIR}/proto/commands.c"
    "${WIDSCAN58_DIR}/proto/rh.c"
    "${WIDSCAN58_DIR}/scan/profile.c"
    "${WIDSCAN58_DIR}/scan/planner.c"
    "${WIDSCAN58_DIR}/scan/metrics.c"
    "${WIDSCAN58_DIR}/scan/lap.c"
    "${WIDSCAN58_DIR}/scan/scanner.c"
    "${WIDSCAN58_DIR}/dsp/psd.c"
    "${WIDSCAN58_DIR}/dsp/fft_eval.c"
    "${WIDSCAN58_DIR}/radio/phy_stubs.c")
# Public: include/ (widscan58.h, the API; frames.h, the wire protocol).
set(WIDSCAN58_INCLUDE_DIRS "${WIDSCAN58_DIR}/include")
set(WIDSCAN58_PRIV_INCLUDE_DIRS "${WIDSCAN58_DIR}" "${WIDSCAN58_DIR}/scan" "${WIDSCAN58_DIR}/radio"
    "${WIDSCAN58_DIR}/dsp" "${WIDSCAN58_DIR}/proto")
set(WIDSCAN58_REQUIRES esp_app_format esp_driver_gpio esp_driver_rmt esp_ringbuf esp_wifi esp_phy esp_timer
    esp_hw_support nvs_flash esp_rom espressif__esp-dsp)
set(WIDSCAN58_LDFRAGMENTS "")

if(IDF_TARGET STREQUAL "esp32s3")
    set(_ws_target "${WIDSCAN58_DIR}/radio/s3")
    list(APPEND WIDSCAN58_SOURCES "${_ws_target}/radio_s3.c" "${_ws_target}/recal_s3.c" "${_ws_target}/s3_fft_rnd.S"
         "${_ws_target}/chip_s3.c")
    set(_ws_wraps "-Wl,--wrap=chip_v7_set_chan_ana")
elseif(IDF_TARGET STREQUAL "esp32c5")
    set(_ws_target "${WIDSCAN58_DIR}/radio/c5")
    list(APPEND WIDSCAN58_SOURCES "${_ws_target}/radio_c5.c" "${_ws_target}/recal_c5.c" "${_ws_target}/chip_c5.c")
    set(WIDSCAN58_LDFRAGMENTS "${_ws_target}/hot_iram.lf")
    set(_ws_wraps "-Wl,--wrap=phy_chip_set_chan_ana"
        # Parts of channel setup a receiver does not need (radio_c5.c, radio_tune).
        "-Wl,--wrap=ets_delay_us" "-Wl,--wrap=phy_wifi_set_tx_gain_new"
        "-Wl,--wrap=phy_set_rx_gain_cal_dc" # counts PHY tracking's recalibrations (recal_c5.c)
        "-Wl,--wrap=phy_write_gain_mem") # records the RX gain table for the PLL-only retune
else()
    message(FATAL_ERROR "Widscan58: no radio backend for ${IDF_TARGET} yet")
endif()
list(APPEND WIDSCAN58_PRIV_INCLUDE_DIRS "${_ws_target}")

# HEAD's commit time (ISO 8601) for INFO. firmware/CMakeLists.txt sets it at
# the project level (version_check.py keeps it current); another project
# gets it here.
if(NOT DEFINED FW_COMMIT_DATE)
    execute_process(COMMAND git log -1 --format=%cI
        WORKING_DIRECTORY "${WIDSCAN58_DIR}"
        OUTPUT_VARIABLE FW_COMMIT_DATE OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(NOT FW_COMMIT_DATE)
        set(FW_COMMIT_DATE "unknown")
    endif()
endif()

function(widscan58_link_options)
    # For INFO only, so a new commit recompiles just commands.c.
    set_source_files_properties("${WIDSCAN58_DIR}/proto/commands.c" PROPERTIES
        COMPILE_DEFINITIONS "FW_COMMIT_DATE=\"${FW_COMMIT_DATE}\"")
    # The capture SRAM aperture must never hold static data (see sram_guard.ld).
    target_link_options(${COMPONENT_LIB} INTERFACE "-T${_ws_target}/sram_guard.ld")
    # rx_recalibrate retunes inside the PHY's own channel setup (esp-sdr
    # technique), and the other wraps above.
    target_link_options(${COMPONENT_LIB} INTERFACE ${_ws_wraps})
endfunction()
