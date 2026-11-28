/* WS_LOCAL_HOST: the widscan58 scanner in this image, as the display's
 * host. The NiceMCU C5 2.8IPS is a complete widscan58: its C5 runs the
 * scanner firmware (firmware/src) and this display, and the touchscreen is
 * the main output. The display sends the same command lines and
 * RotorHazard bytes it would send over its UART; firmware/src/proto/
 * commands.c answers them, and the scanner's frames go straight into the
 * display's parser (link.c). No UART, no USB CDC, no second board.
 * GPL-3.0-or-later. */
#include "board.h"

#include <stddef.h>
#include <stdint.h>

#if WS_LOCAL_HOST
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

#include "commands.h"
#include "frames.h"
#include "gpio_out.h"
#include "radio.h"
#include "rh.h"
#include "scanner.h"

/* The firmware's own link API (firmware/src/proto/link.h), which this file
 * implements over the display's parser instead of a port. Include it by
 * path: display/src/link.h is a different module with the same name. */
#include "../../../firmware/src/proto/link.h"

#include "local_host.h"

/* display/src/link.c */
void link_rx(const uint8_t *p, size_t n);

static const char *TAG = "local_host";

#define OUT_BYTES 8192 /* one combined reply/frame, at most 8 KB */
#define IN_BYTES 1024  /* command lines and RotorHazard requests */

static RingbufHandle_t out;      /* firmware output -> parser, in order */
static StreamBufferHandle_t in;  /* display commands -> commands.c */
static volatile uint32_t drops;
static volatile bool streaming; /* frames allowed (link_set_streaming) */
static volatile link_port_t port = LINK_UART;
static bool booted, started;

/* ---- the firmware's link API, on the display instead of a port ---- */

static IRAM_ATTR bool frame_put(uint8_t type, const void *a, size_t alen, const void *b, size_t blen, size_t min_free,
                                TickType_t wait) {
    if (!streaming) return false; /* not a drop: nobody is listening for frames */
    size_t len = alen + blen;
    size_t total = sizeof(frame_header_t) + len + 4;
    if (len > 0xffff || (min_free && xRingbufferGetCurFreeSize(out) < total + min_free)) {
        drops++;
        return false;
    }
    void *slot;
    if (xRingbufferSendAcquire(out, &slot, total, wait) != pdTRUE) {
        drops++;
        return false;
    }
    uint8_t *p = slot;
    frame_header_t h = {FRAME_SYNC0, FRAME_SYNC1, type, PROTO_VERSION, (uint16_t)len};
    memcpy(p, &h, sizeof(h));
    if (alen) memcpy(p + sizeof(h), a, alen);
    if (blen) memcpy(p + sizeof(h) + alen, b, blen);
    uint32_t crc = esp_rom_crc32_le(0, p, sizeof(h) + len);
    memcpy(p + sizeof(h) + len, &crc, 4);
    xRingbufferSendComplete(out, slot);
    return true;
}

IRAM_ATTR bool link_frame(uint8_t type, const void *a, size_t alen, const void *b, size_t blen, size_t min_free) {
    return frame_put(type, a, alen, b, blen, min_free, 0);
}

bool link_frame_wait(uint8_t type, const void *a, size_t alen, const void *b, size_t blen, uint32_t wait_ms) {
    return frame_put(type, a, alen, b, blen, 0, pdMS_TO_TICKS(wait_ms));
}

bool link_raw(const void *data, size_t n) {
    if (xRingbufferSend(out, data, n, pdMS_TO_TICKS(100)) != pdTRUE) {
        drops++;
        return false;
    }
    return true;
}

bool link_text(const char *text) { return link_raw(text, strlen(text)); }

void link_set_streaming(bool on) { streaming = on; }
IRAM_ATTR bool link_streaming(void) { return streaming; }

void link_flush(void) {
    size_t size;
    void *item;
    while ((item = xRingbufferReceive(out, &size, 0)) != NULL) vRingbufferReturnItem(out, item);
}

bool link_printf(const char *fmt, ...) {
    char buffer[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, ap);
    va_end(ap);
    return link_text(buffer);
}

uint32_t link_drops(void) { return drops; }

unsigned link_fill_permille(void) {
    size_t free = xRingbufferGetCurFreeSize(out), max = xRingbufferGetMaxItemSize(out);
    return free >= max ? 0 : (unsigned)(1000 - free * 1000 / max);
}

size_t link_capacity(void) { return xRingbufferGetMaxItemSize(out); }

link_port_t link_port(void) { return port; }

int link_read(uint8_t *buf, size_t capacity, uint32_t timeout_ms) {
    return (int)xStreamBufferReceive(in, buf, capacity,
                                     timeout_ms == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms));
}

/* ---- moving bytes both ways ---- */

void local_host_send(const char *line) {
    if (!in) return;
    size_t n = strlen(line);
    xStreamBufferSend(in, line, n, pdMS_TO_TICKS(50));
    xStreamBufferSend(in, "\n", 1, pdMS_TO_TICKS(50));
}

void local_host_send_bytes(const uint8_t *p, size_t n) {
    if (in) xStreamBufferSend(in, p, n, pdMS_TO_TICKS(50));
}

/* The one task that parses the scanner's output, as the UART's rx task
 * does on the CYD. Its priority is above the UI's and the scanner's. */
static void out_task(void *arg) {
    (void)arg;
    for (;;) {
        size_t n;
        uint8_t *p = xRingbufferReceive(out, &n, portMAX_DELAY);
        if (!p) continue;
        link_rx(p, n);
        vRingbufferReturnItem(out, p);
    }
}

/* The scanner's boot, in firmware/src/main.c's order. The display's memory
 * (LVGL's buffers and objects) is already allocated by the time link_init
 * calls this. */
void local_host_init(void) {
    in = xStreamBufferCreate(IN_BYTES, 1);
    out = xRingbufferCreate(OUT_BYTES, RINGBUF_TYPE_NOSPLIT);
    if (!in || !out) {
        ESP_LOGE(TAG, "no memory for the local link");
        return;
    }
    xTaskCreatePinnedToCore(out_task, "host_out", 3072, NULL, 6, NULL, 0);
    gpio_out_init(); /* saved board outputs, then the UART's pins */
    esp_err_t e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) ESP_LOGE(TAG, "event loop: %s", esp_err_to_name(e));
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    if ((e = esp_wifi_init(&cfg)) != ESP_OK) goto fail;
    if ((e = esp_wifi_set_storage(WIFI_STORAGE_RAM)) != ESP_OK) goto fail;
    if ((e = esp_wifi_set_mode(WIFI_MODE_NULL)) != ESP_OK) goto fail;
    if ((e = esp_wifi_start()) != ESP_OK) goto fail;
    if ((e = esp_wifi_set_ps(WIFI_PS_NONE)) != ESP_OK) goto fail;
    if ((e = esp_wifi_set_promiscuous(true)) != ESP_OK) goto fail;
    if ((e = esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE)) != ESP_OK) goto fail;
    if ((e = radio_init()) != ESP_OK) goto fail;
    if ((e = rh_init()) != ESP_OK) goto fail;
    if ((e = scanner_init()) != ESP_OK) goto fail;
    commands_task_start(); /* the display's host task talks to it */
    booted = true;
    ESP_LOGI(TAG, "scanner up, heap %u (largest %u)", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    return;
fail:
    ESP_LOGE(TAG, "scanner boot: %s", esp_err_to_name(e));
}

/* Last in app_main: the scan task rarely yields (firmware/src/main.c). */
void local_host_start_scan(void) {
    if (!booted || started) return;
    started = true;
    esp_err_t e = scanner_start();
    if (e != ESP_OK) ESP_LOGE(TAG, "scanner start: %s", esp_err_to_name(e));
}

#else /* !WS_LOCAL_HOST */

/* The stock RF test archive asks for this; the scanner's main.c defines it
 * in firmware/, where this file is not built. */
int cmd_parse(char *cmd, char *name, int *argc, char **argv) {
    (void)cmd;
    (void)name;
    (void)argc;
    (void)argv;
    return -1;
}

void local_host_init(void) {}
void local_host_start_scan(void) {}
void local_host_send(const char *line) { (void)line; }
void local_host_send_bytes(const uint8_t *p, size_t n) {
    (void)p;
    (void)n;
}

#endif /* WS_LOCAL_HOST */
