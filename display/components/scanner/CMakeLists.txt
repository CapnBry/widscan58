# The widscan58 scanner (firmware/src/widscan58.cmake) as a component of the
# ESP32-C5 display images: the board is a complete widscan58, so the
# display runs the scanner itself instead of talking to a second C5 over a
# UART. firmware/src/main.c and the serial link transport stay out: the
# display's hostlink_local.c is the link's transport (into the display's
# parser) and boots the scanner from the display's own startup.
# GPL-3.0-or-later.
# Only the C5 boards' WS_HOSTLINK=local builds run it (display_ui requires
# it there); IDF still reads this file for the other targets.
if(NOT IDF_TARGET STREQUAL "esp32c5")
    idf_component_register()
    return()
endif()
include(${CMAKE_CURRENT_LIST_DIR}/../../../firmware/src/widscan58.cmake)

# No WIDSCAN58_LDFRAGMENTS (hot_iram.lf): on the C5, IRAM and the internal
# heap share one SRAM, and this image's internal heap carries the display
# too. The scan loop's own functions are still IRAM_ATTR; its library calls
# run from flash, a little slower.
idf_component_register(SRCS ${WIDSCAN58_SOURCES}
    INCLUDE_DIRS ${WIDSCAN58_INCLUDE_DIRS}
    PRIV_INCLUDE_DIRS ${WIDSCAN58_PRIV_INCLUDE_DIRS}
    REQUIRES ${WIDSCAN58_REQUIRES})

widscan58_link_options()
