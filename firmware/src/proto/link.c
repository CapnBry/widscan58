/* The output queue and framing (link.h), independent of the transport.
 * GPL-3.0-or-later. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/task.h"
#include "frames.h"
#include "link.h"

static const link_transport_t *tp;
static RingbufHandle_t queue;
static volatile uint32_t drops;
static volatile bool streaming; /* frames allowed (link_set_streaming); off at boot */

static void link_task(void *arg) {
    (void)arg;
    for (;;) {
        size_t size;
        uint8_t *item = xRingbufferReceive(queue, &size, portMAX_DELAY);
        if (!item) continue;
        if (tp->write(item, size) < size) drops++;
        vRingbufferReturnItem(queue, item);
    }
}

void link_start(const link_transport_t *transport) {
    tp = transport;
    queue = xRingbufferCreate(tp->queue_bytes, RINGBUF_TYPE_NOSPLIT);
    xTaskCreatePinnedToCore(link_task, "link", tp->task_stack, NULL, tp->task_priority, NULL, portNUM_PROCESSORS - 1);
}

size_t link_capacity(void) { return xRingbufferGetMaxItemSize(queue); }
uint32_t link_drops(void) { return drops; }
unsigned link_fill_permille(void) {
    /* A no-split ring reports at most its largest possible item as free. */
    size_t free = xRingbufferGetCurFreeSize(queue), max = xRingbufferGetMaxItemSize(queue);
    return free >= max ? 0 : (unsigned)(1000 - free * 1000 / max);
}

static IRAM_ATTR bool frame_put(uint8_t type, const void *a, size_t alen, const void *b, size_t blen, size_t min_free,
                      TickType_t wait) {
    if (!streaming) return false; /* not a drop: nobody is listening for frames */
    size_t len = alen + blen;
    size_t total = sizeof(frame_header_t) + len + 4;
    if (len > 0xffff || (min_free && xRingbufferGetCurFreeSize(queue) < total + min_free)) {
        drops++;
        return false;
    }
    void *slot;
    if (xRingbufferSendAcquire(queue, &slot, total, wait) != pdTRUE) {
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
    xRingbufferSendComplete(queue, slot);
    return true;
}

IRAM_ATTR bool link_frame(uint8_t type, const void *a, size_t alen, const void *b, size_t blen, size_t min_free) {
    return frame_put(type, a, alen, b, blen, min_free, 0);
}

bool link_frame_wait(uint8_t type, const void *a, size_t alen, const void *b, size_t blen, uint32_t wait_ms) {
    return frame_put(type, a, alen, b, blen, 0, pdMS_TO_TICKS(wait_ms));
}

bool link_raw(const void *data, size_t n) {
    if (xRingbufferSend(queue, data, n, pdMS_TO_TICKS(100)) != pdTRUE) {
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
    while ((item = xRingbufferReceive(queue, &size, 0)) != NULL) vRingbufferReturnItem(queue, item);
}

bool link_printf(const char *fmt, ...) {
    char buffer[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, ap);
    va_end(ap);
    return link_text(buffer);
}

int link_read(uint8_t *buf, size_t capacity, uint32_t timeout_ms) { return tp->read(buf, capacity, timeout_ms); }

link_port_t link_port(void) { return tp->port(); }

const char *link_port_name(void) {
    switch (link_port()) {
    case LINK_UART: return "uart";
    case LINK_LOCAL: return "local";
    default: return "usb";
    }
}
