/* The hostlink's local backend (WS_HOSTLINK=local, hostlink_backend.h):
 * the widscan58 scanner in this image, as the display's host. The ESP32-C5
 * boards (NiceMCU C5 2.8IPS, NM-CYD-C5) are complete widscan58s: the C5
 * runs the scanner firmware (firmware/src) and this display, and the
 * touchscreen is the main output. The display sends the same command lines and
 * RotorHazard bytes it would send over its UART; firmware/src/proto/
 * commands.c answers them, and the scanner's output (its link, with this
 * file as the transport) goes straight into the display's parser
 * (hostlink_rx). No UART, no USB CDC, no second board.
 * GPL-3.0-or-later. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"

#include "hostlink.h"
#include "hostlink_backend.h"
#include "widscan58.h" /* the scanner's API: boot, start, link transport */

static const char *TAG = "hostlink_local";

#define IN_BYTES 1024 /* command lines and RotorHazard requests */

static StreamBufferHandle_t in; /* display commands -> commands.c */
static bool booted, started;

/* ---- the scanner's link transport: its output into the display's parser ---- */

/* The link task hands each queued item here, in order, as the UART
 * backend's rx task does (hostlink_uart.c). */
static size_t local_write(const uint8_t *data, size_t n) {
    hostlink_rx(data, n);
    return n;
}

static int local_read(uint8_t *buf, size_t capacity, uint32_t timeout_ms) {
    return (int)xStreamBufferReceive(in, buf, capacity,
                                     timeout_ms == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms));
}

static link_port_t local_port(void) { return LINK_LOCAL; }

static const link_transport_t local = {
    .write = local_write,
    .read = local_read,
    .port = local_port,
    .queue_bytes = 8192, /* one combined reply/frame, at most 8 KB */
    .task_priority = 6,  /* above the UI, the scanner and the host task */
    .task_stack = 3072,  /* hostlink_rx: the parser and the model */
};

/* ---- the display's side ---- */

static void be_send(const char *line) {
    if (!in) return;
    size_t n = strlen(line);
    xStreamBufferSend(in, line, n, pdMS_TO_TICKS(50));
    xStreamBufferSend(in, "\n", 1, pdMS_TO_TICKS(50));
}

static void be_send_bytes(const uint8_t *p, size_t n) {
    if (in) xStreamBufferSend(in, p, n, pdMS_TO_TICKS(50));
}

/* The scanner's boot (firmware/src/boot.c), as firmware/src/main.c runs it.
 * The display's memory (LVGL's buffers and objects) is already allocated by
 * the time hostlink_init calls this. */
static void be_init(void) {
    widscan58_chip_init();
    in = xStreamBufferCreate(IN_BYTES, 1);
    if (!in) {
        ESP_LOGE(TAG, "no memory for the local link");
        return;
    }
    link_start(&local);
    const char *step;
    esp_err_t e = widscan58_boot(&step);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "scanner boot: %s %s", step, esp_err_to_name(e));
        return;
    }
    booted = true;
    ESP_LOGI(TAG, "scanner up, heap %u (largest %u)", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}

/* Last in app_main (hostlink_start): the scan task rarely yields
 * (firmware/src/main.c). */
static void be_start(void) {
    if (!booted || started) return;
    started = true;
    esp_err_t e = scanner_start();
    if (e != ESP_OK) ESP_LOGE(TAG, "scanner start: %s", esp_err_to_name(e));
}

const hostlink_backend_t hostlink_backend = {
    .where = "the scanner in this image",
    .init = be_init,
    .start = be_start,
    .send = be_send,
    .send_bytes = be_send_bytes,
};
