/* GPL-3.0-or-later. */
#include "hostlink.h"

#include "board.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "host.h"
#include "hostlink_backend.h"
#include "model.h"
#include "parser.h"

static void on_line(const char *line) {
    model_line(line);
    host_on_line(line);
}

static volatile bool raw;
static StreamBufferHandle_t raw_buf;

void hostlink_set_raw(bool on) {
    raw = on;
    hostlink_raw_flush();
}
bool hostlink_is_raw(void) { return raw; }

void hostlink_raw_flush(void) {
    uint8_t b[64];
    while (xStreamBufferReceive(raw_buf, b, sizeof(b), 0)) {
    }
}

size_t hostlink_raw_read(uint8_t *p, size_t n, int timeout_ms) {
    size_t got = 0;
    TickType_t end = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);
    while (got < n) {
        TickType_t now = xTaskGetTickCount();
        if ((int32_t)(end - now) <= 0) break;
        got += xStreamBufferReceive(raw_buf, p + got, n - got, end - now);
    }
    return got;
}

void hostlink_rx(const uint8_t *p, size_t n) {
    if (raw) xStreamBufferSend(raw_buf, p, n, 0);
    else parser_feed(p, n);
}

void hostlink_init(void) {
    parser_init(on_line, model_frame);
    raw_buf = xStreamBufferCreate(2048, 1);
    hostlink_backend.init();
}

void hostlink_start(void) {
    if (hostlink_backend.start) hostlink_backend.start();
}

void hostlink_send(const char *line) { hostlink_backend.send(line); }
void hostlink_send_bytes(const uint8_t *p, size_t n) { hostlink_backend.send_bytes(p, n); }
const char *hostlink_where(void) { return hostlink_backend.where; }

bool hostlink_ui_next(uint32_t loop_ms, bool sync, bool input) {
    static TickType_t last;
    if (hostlink_backend.ui_next) return hostlink_backend.ui_next(loop_ms, sync, input);
    TickType_t due = last + pdMS_TO_TICKS(loop_ms), now = xTaskGetTickCount();
    if ((int32_t)(due - now) > 0) vTaskDelay(due - now);
    last = xTaskGetTickCount();
    return true;
}
bool hostlink_has_passthru(void) { return BOARD_HAS_PASSTHRU && hostlink_backend.passthru; }
void hostlink_passthru_run(void) {
    if (hostlink_has_passthru()) hostlink_backend.passthru();
}
