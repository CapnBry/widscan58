# The widscan58 image: the scanner (widscan58.cmake), main.c and the serial
# link transport (USB Serial/JTAG and the host UART).
include(${CMAKE_CURRENT_LIST_DIR}/widscan58.cmake)

idf_component_register(SRCS "main.c" "proto/link_serial.c" ${WIDSCAN58_SOURCES}
    INCLUDE_DIRS ${WIDSCAN58_INCLUDE_DIRS}
    PRIV_INCLUDE_DIRS ${WIDSCAN58_PRIV_INCLUDE_DIRS}
    LDFRAGMENTS ${WIDSCAN58_LDFRAGMENTS}
    REQUIRES ${WIDSCAN58_REQUIRES} esp_driver_uart esp_driver_usb_serial_jtag)

widscan58_link_options()
