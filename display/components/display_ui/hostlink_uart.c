/* The hostlink's UART backend (WS_HOSTLINK=uart, hostlink_backend.h): a
 * widscan58 on the board's HOSTLINK_UART, at HOSTLINK_BAUD. GPL-3.0-or-later. */
#include <string.h>

#include "board.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hostlink.h"
#include "hostlink_backend.h"
#include "passthru.h"

#ifndef HOSTLINK_UART
#error "WS_HOSTLINK=uart needs HOSTLINK_UART, HOSTLINK_TX_GPIO and HOSTLINK_RX_GPIO in the board header"
#endif

#define PORT HOSTLINK_UART
#define STR_(x) #x
#define STR(x) STR_(x)

static void rx_task(void *arg) {
    static uint8_t buf[512];
    for (;;) {
        /* Wait for one byte, then take what is there: asking for a full
         * buffer would hold a short RotorHazard reply until the timeout. */
        int n = uart_read_bytes(PORT, buf, 1, portMAX_DELAY);
        if (n <= 0) continue;
        size_t more = 0;
        uart_get_buffered_data_len(PORT, &more);
        if (more > sizeof(buf) - 1) more = sizeof(buf) - 1;
        if (more) n += uart_read_bytes(PORT, buf + 1, more, 0);
        hostlink_rx(buf, n);
    }
}

static void be_init(void) {
    uart_config_t cfg = {
        .baud_rate = HOSTLINK_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    /* ~45 KB/s of frames in monitor mode: 8 KB is ~180 ms of slack. */
    ESP_ERROR_CHECK(uart_driver_install(PORT, 8192, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(PORT, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(PORT, HOSTLINK_TX_GPIO, HOSTLINK_RX_GPIO, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    gpio_pullup_en(HOSTLINK_RX_GPIO); /* idle high with nothing connected */
    uart_set_rx_timeout(PORT, 2);  /* hand bytes over after 2 idle symbols (~22 us) */
    xTaskCreatePinnedToCore(rx_task, "hostlink_rx", 4096, NULL, 6, NULL, 0);
}

static void be_send(const char *line) {
    uart_write_bytes(PORT, line, strlen(line));
    uart_write_bytes(PORT, "\n", 1);
}

static void be_send_bytes(const uint8_t *p, size_t n) { uart_write_bytes(PORT, p, n); }

const hostlink_backend_t hostlink_backend = {
    .where = "UART: TX GPIO" STR(HOSTLINK_TX_GPIO) ", RX GPIO" STR(HOSTLINK_RX_GPIO),
    .passthru = passthru_run,
    .init = be_init,
    .send = be_send,
    .send_bytes = be_send_bytes,
};
