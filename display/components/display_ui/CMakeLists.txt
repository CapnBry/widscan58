# GPL-3.0-or-later.
# The display: screens, host protocol, boards, drivers, the simulator and
# (on the NiceMCU C5 2.8IPS) the scanner as the local host. A component of
# its own so that its .bss can go to PSRAM as a whole (display_extram.lf):
# the C5's scanner leaves almost no internal DRAM below its RF capture bank.
file(GLOB SRCS "*.c")
# What every board needs, then each board's own (board.h), by target:
# requirements are resolved before Kconfig is read, so they cannot follow
# CONFIG_ values. A second board on a target that needs other components
# adds them to that target's list (unused ones only cost build time).
set(REQS lvgl esp_lcd esp_driver_spi esp_driver_gpio esp_driver_ledc esp_driver_uart esp_timer esp_pm nvs_flash)
set(EMBED "")
set(LDFRAGMENTS "")
if(IDF_TARGET STREQUAL "esp32")
    # CYD: the RemoteID receiver's radios, the lap callouts' DAC and words
    # (tools/gen_voice.py).
    list(APPEND REQS esp_wifi bt esp_driver_dac)
    list(APPEND EMBED "../../voice/voice.bin")
elseif(IDF_TARGET STREQUAL "esp32s3")
    # ES3C35P: the USB Serial/JTAG console, the touch's I2C.
    list(APPEND REQS esp_driver_usb_serial_jtag vfs esp_driver_i2c)
elseif(IDF_TARGET STREQUAL "esp32c5")
    # NiceMCU C5 2.8IPS: the CST816D touch's I2C, the USB Serial/JTAG
    # console, and the display's zero-initialized state in PSRAM
    # (display_extram.lf, libdisplay_ui.a). With the scanner (nicemcu,
    # not nicemcu-sim): the scanner component, its radio and the
    # sram_guard.ld that keeps its RF capture bank clear.
    list(APPEND REQS esp_driver_usb_serial_jtag vfs esp_driver_i2c
         scanner esp_wifi esp_phy esp_hw_support esp_rom esp_event)
    if(NOT WS_NO_EXTRAM) # debug: keep the display's bss internal
        set(LDFRAGMENTS "${CMAKE_CURRENT_LIST_DIR}/display_extram.lf")
    endif()
endif()
idf_component_register(
    SRCS ${SRCS}
    # The wire protocol is the firmware's own header, shared, not copied.
    INCLUDE_DIRS "." "../../../firmware/src/proto"
    REQUIRES ${REQS}
    LDFRAGMENTS ${LDFRAGMENTS}
    EMBED_FILES ${EMBED})
