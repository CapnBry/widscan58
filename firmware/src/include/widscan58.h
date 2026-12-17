/* The scanner's public API, for an image that runs it beside other code
 * (display/, the ESP32-C5 display boards): boot it, start the scan, and be
 * its link's transport. The wire protocol is frames.h, next to this.
 * firmware/src/main.c is the reference user. GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/* ---- boot (boot.c) ---- */

/* Chip fix-ups, first thing in app_main (radio/<target>/chip_<target>.c). */
void widscan58_chip_init(void);

/* After nvs_flash_init and link_start: the saved GPIO outputs, the Wi-Fi
 * driver in WIFI_MODE_NULL (it brings up the PHY), the radio, the lap timer
 * seats, the scanner and the command task, in that order. On failure,
 * returns the error and sets *failed_step to the failed call as written in
 * boot.c. */
esp_err_t widscan58_boot(const char **failed_step);

/* Start the scan task (scanner.c). Last in the boot: it rarely yields to
 * lower priorities (main included), so everything else must be set up
 * first. */
esp_err_t scanner_start(void);

/* Called by the scan task after each hop, rotation_end after the last LO of
 * a rotation; it may block there, so that an image sharing the core with
 * the scan runs its own work between hops. NULL: none. Set after
 * widscan58_boot. */
typedef void (*scanner_hop_hook_t)(bool rotation_end);
void scanner_set_hop_hook(scanner_hop_hook_t hook);

/* ---- the link's transport (proto/link.c) ---- */

typedef enum { LINK_USB, LINK_UART, LINK_LOCAL } link_port_t;

/* Where the link's queued output goes and the host's input comes from. */
typedef struct {
    /* Hand one queued item (a frame, a reply, raw bytes) to the host; called
     * from the link task only. Returns the bytes taken: fewer counts a drop. */
    size_t (*write)(const uint8_t *data, size_t n);
    /* Read up to capacity bytes of the host's input, waiting up to
     * timeout_ms for the first (UINT32_MAX: forever); returns the count. A
     * transport with several ports switches here, and drops the queued
     * output when it does (link_flush, proto/link.h). */
    int (*read)(uint8_t *buf, size_t capacity, uint32_t timeout_ms);
    link_port_t (*port)(void);
    size_t queue_bytes;     /* the output queue, the one output buffer */
    unsigned task_priority; /* the link task's, which calls write */
    unsigned task_stack;    /* its stack, bytes */
} link_transport_t;

/* Creates the output queue and the link task. The transport must stay valid. */
void link_start(const link_transport_t *transport);
