# GPL-3.0-or-later.
# The display application's main: everything else is the display_ui
# component, whose zero-initialized state goes to PSRAM on the C5.
idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES display_ui lvgl esp_timer)
