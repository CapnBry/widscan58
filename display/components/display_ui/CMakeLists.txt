# GPL-3.0-or-later.
# The display: screens, host protocol, boards, drivers, and one hostlink
# backend. A component of its own so that its .bss can go to PSRAM as a
# whole (display_extram.lf): the C5's scanner leaves almost no internal
# DRAM below its RF capture bank.
#
# The hostlink backend (hostlink_backend.h) is the build property
# WS_HOSTLINK (../../CMakeLists.txt, from platformio.ini): uart, sim or
# local. Only hostlink_<backend>.c of the three is built. A build property,
# not a plain variable: IDF reads this file a first time in script mode to
# resolve the requirements, and sees only build properties there.
idf_build_get_property(hostlink WS_HOSTLINK)
file(GLOB SRCS "*.c")
list(FILTER SRCS EXCLUDE REGEX "/hostlink_(uart|sim|local)\\.c$")
list(APPEND SRCS "hostlink_${hostlink}.c")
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
    # The C5 boards (one image): the board partition (hw.c), the CST816D
    # touch's I2C, the USB Serial/JTAG console, and the display's zero-initialized state in PSRAM
    # (display_extram.lf, libdisplay_ui.a).
    # The lap callouts: I2S PDM and the words.
    list(APPEND REQS esp_driver_usb_serial_jtag vfs esp_driver_i2c esp_driver_i2s esp_partition esp_rom)
    list(APPEND EMBED "../../voice/voice.bin")
    set(LDFRAGMENTS "${CMAKE_CURRENT_LIST_DIR}/display_extram.lf")
endif()
if(hostlink STREQUAL "local")
    # The scanner in this image (hostlink_local.c), with its radio and the
    # sram_guard.ld that keeps its RF capture bank clear. The C5 only: the
    # scanner component is empty on other targets.
    if(NOT IDF_TARGET STREQUAL "esp32c5")
        message(FATAL_ERROR "WS_HOSTLINK=local needs an ESP32-C5 (target ${IDF_TARGET})")
    endif()
    list(APPEND REQS scanner)
endif()
idf_component_register(
    SRCS ${SRCS}
    # The wire protocol (frames.h) is the firmware's own header, shared, not
    # copied; firmware/src/include is the scanner's public header dir.
    INCLUDE_DIRS "." "../../../firmware/src/include"
    REQUIRES ${REQS}
    LDFRAGMENTS ${LDFRAGMENTS}
    EMBED_FILES ${EMBED})
