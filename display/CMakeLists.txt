cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# One component lock per target (as firmware/): the component manager
# rewrites the lock's target field on every build.
idf_build_set_property(DEPENDENCIES_LOCK ${CMAKE_CURRENT_LIST_DIR}/dependencies.lock.${IDF_TARGET})
# The display's link to its widscan58 (components/display_ui/
# hostlink_backend.h): uart (default), sim or local, from platformio.ini's
# board_build.cmake_extra_args. A build property, so that the components'
# requirements can follow it.
if(NOT WS_HOSTLINK)
    set(WS_HOSTLINK uart)
endif()
if(NOT WS_HOSTLINK MATCHES "^(uart|sim|local)$")
    message(FATAL_ERROR "WS_HOSTLINK must be uart, sim or local, not '${WS_HOSTLINK}'")
endif()
idf_build_set_property(WS_HOSTLINK ${WS_HOSTLINK})
# Only our component and what it requires (see firmware/CMakeLists.txt).
set(COMPONENTS src __pio_env)
project(widscan58-display)
