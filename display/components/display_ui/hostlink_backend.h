/* The hostlink's backend: where the display's widscan58 is. One per image,
 * picked by CMake (WS_HOSTLINK in platformio.ini; display_ui/CMakeLists.txt):
 *   uart   hostlink_uart.c   a widscan58 on the board's UART (board.h's
 *                            HOSTLINK_UART, HOSTLINK_TX_GPIO, HOSTLINK_RX_GPIO)
 *   sim    hostlink_sim.c    the built-in simulator
 *   local  hostlink_local.c  the scanner in this image (ESP32-C5 boards)
 * Each defines hostlink_backend; hostlink.c is its only user. Its input
 * (frames, replies, RotorHazard bytes) goes to hostlink_rx.
 * GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    /* Shown while the display searches for its widscan58. */
    const char *where;
    /* Passthrough flashing to the widscan58 (passthru_run: over the UART
     * backend's link UART); NULL: none. Only here is it referenced, so
     * other backends' images leave passthru.c's buffers out. */
    void (*passthru)(void);
    /* From hostlink_init, after the parser and the raw stream exist. */
    void (*init)(void);
    /* Last in app_main (hostlink_start); NULL: nothing to start. */
    void (*start)(void);
    /* One command line, the newline added; raw RotorHazard bytes. */
    void (*send)(const char *line);
    void (*send_bytes)(const uint8_t *p, size_t n);
    /* The UI loop's wait for its next pass (hostlink_ui_next); NULL: a
     * full pass every loop_ms. */
    bool (*ui_next)(uint32_t loop_ms, bool sync, bool input);
} hostlink_backend_t;

extern const hostlink_backend_t hostlink_backend;
