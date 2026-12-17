/* The hostlink's local backend (WS_HOSTLINK=local, hostlink_backend.h):
 * the widscan58 scanner in this image, as the display's host. The ESP32-C5
 * boards (NiceMCU C5 2.8IPS, NM-CYD-C5) are complete widscan58s: the C5
 * runs the scanner firmware (firmware/src) and this display, and the
 * touchscreen is the main output. The display sends the same command lines and
 * RotorHazard bytes it would send over its UART; firmware/src/proto/
 * commands.c answers them, and the scanner's output (its link, with this
 * file as the transport) goes straight into the display's parser
 * (hostlink_rx). No UART, no USB CDC, no second board.
 *
 * The scan and the UI share the one core at the same priority. Rather
 * than take turns by the tick, the UI runs between hops: the scan's hop
 * hook finds the UI waiting, wakes it and stays paused until the UI's next
 * wait (or RESUME_MS). After a rotation that is a full pass, which sees
 * every LO's new spectrum at once (SPEC 1, host.c); while a press is in
 * progress, also an input-only turn every 2nd hop (INPUT_US). The scan's
 * hops run without the UI in the middle. Only when the UI asks (sync:
 * monitor mode); otherwise the two take turns by the tick, so that a long
 * redraw does not leave a gap in lap timer mode's samples.
 * GPL-3.0-or-later. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

#include "hostlink.h"
#include "hostlink_backend.h"
#include "widscan58.h" /* the scanner's API: boot, start, link transport */

static const char *TAG = "hostlink_local";

#define IN_BYTES 1024 /* command lines and RotorHazard requests */

static StreamBufferHandle_t in; /* display commands -> commands.c */
static bool booted, started;

/* ---- the UI's turns between the scan's hops ---- */

#define ROT_WAIT_MS 100   /* the longest wait for a rotation's end while scanning */
#define HOP_RECENT_MS 200 /* a turn came this recently: scanning */
#define RESUME_MS 250     /* the scan's longest pause for one UI turn */
#define INPUT_US 8000     /* input turns this long after the scan went on: every 2nd ~4.6 ms hop */

static SemaphoreHandle_t hop_end, resume;
static bool ui_waiting;   /* the UI is in be_ui_next; taken by one hop's end */
static bool input_wanted; /* the UI wants input turns between passes */
static bool input_turn;   /* this turn: input only */
static bool paused;       /* the scan waits for this turn to end */
static int64_t resumed_us; /* when the scan last went on after a turn */
static TickType_t last_pass, last_turn;

/* The scan task, after each hop. */
static void hop_hook(bool rotation_end) {
    if (!rotation_end && !(input_wanted && esp_timer_get_time() - resumed_us >= INPUT_US)) return;
    if (!__atomic_exchange_n(&ui_waiting, false, __ATOMIC_SEQ_CST)) return;
    input_turn = !rotation_end;
    xSemaphoreTake(resume, 0); /* a release that came after a timed-out pause */
    xSemaphoreGive(hop_end);
    xSemaphoreTake(resume, pdMS_TO_TICKS(RESUME_MS));
    resumed_us = esp_timer_get_time();
}

/* The UI task, between turns: lets the scan go on, then waits for its next
 * rotation's end (a full pass, at least loop_ms after the last one began)
 * or, with input, an input turn. Without sync, or while the scan is stopped
 * (no turn within HOP_RECENT_MS), a full pass every loop_ms. */
static bool be_ui_next(uint32_t loop_ms, bool sync, bool input) {
    if (paused) {
        paused = false;
        xSemaphoreGive(resume);
    }
    input_wanted = input;
    TickType_t now = xTaskGetTickCount(), period = pdMS_TO_TICKS(loop_ms);
    int32_t left = (int32_t)(last_pass + period - now);
    if (!sync) {
        if (left > 0) vTaskDelay(left);
        last_pass = xTaskGetTickCount();
        return true;
    }
    bool scanning = now - last_turn < pdMS_TO_TICKS(HOP_RECENT_MS);
    if (scanning && left > 0) vTaskDelay(left);
    TickType_t wait = scanning ? pdMS_TO_TICKS(ROT_WAIT_MS) : left > 0 ? left : 1;
    __atomic_store_n(&ui_waiting, true, __ATOMIC_SEQ_CST);
    bool got = xSemaphoreTake(hop_end, wait) == pdTRUE;
    /* Timed out, unless a hop's end took the flag meanwhile: its give is on
     * the way. */
    if (!got && !__atomic_exchange_n(&ui_waiting, false, __ATOMIC_SEQ_CST)) got = xSemaphoreTake(hop_end, portMAX_DELAY);
    bool full = !got || !input_turn;
    now = xTaskGetTickCount();
    if (got) {
        paused = true;
        last_turn = now;
    }
    if (full) last_pass = now;
    return full;
}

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
    hop_end = xSemaphoreCreateBinary();
    resume = xSemaphoreCreateBinary();
    if (!in || !hop_end || !resume) {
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
    scanner_set_hop_hook(hop_hook);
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
    .ui_next = be_ui_next,
};
