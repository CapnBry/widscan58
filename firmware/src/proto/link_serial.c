/* The host link's serial transport: USB Serial/JTAG and the host UART,
 * whichever last sent something gets the output. GPL-3.0-or-later. */
#include "link_serial.h"

#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "link.h"

#if RX_TARGET_C5
/* The C5 heap is ~125 KB once the 128 KiB capture bank is reserved, and Wi-Fi
 * needs much of what's left. RAWIQ goes out in chunks, so the queue only has
 * to hold a reply (3 KB) and ride out short host stalls. The queue is the one
 * output buffer for both ports: the USB driver's ring only keeps the endpoint
 * fed, and the UART writes straight to its FIFO. */
#define LINK_QUEUE_BYTES (16 * 1024)
#define LINK_USB_TX_BYTES 2048
#else
#define LINK_QUEUE_BYTES (72 * 1024)
#define LINK_USB_TX_BYTES 16384
#endif
#define LINK_RX_BYTES 512
/* The host UART: UART0, whose pins are GPIO settings (gpio_out.c,
 * GPIO <n> TX|RX; on the C5 11 and 12, the ROM's). Never uart_driver_delete
 * it: that gates UART0's clock, which wedges a rev 1.0 C5 on a USB reset
 * (radio/c5/chip_c5.c). */
#define HOST_UART UART_NUM_0
#define HOST_UART_BAUD 921600
static volatile link_port_t port; /* the host that last sent something gets the output */

static size_t serial_write(const uint8_t *item, size_t size) {
    size_t done = 0;
    if (port == LINK_UART) {
        /* Blocks until all of it is in the FIFO: the line always drains. */
        int n = uart_write_bytes(HOST_UART, item, size);
        if (n > 0) done = (size_t)n;
    } else {
        /* With no host attached the USB FIFO never drains; drop quickly. */
        while (done < size) {
            /* The driver cannot accept a write larger than its TX buffer. */
            size_t chunk = size - done > LINK_USB_TX_BYTES ? LINK_USB_TX_BYTES : size - done;
            int n = usb_serial_jtag_write_bytes(item + done, chunk, pdMS_TO_TICKS(50));
            if (n <= 0) break;
            done += (size_t)n;
        }
    }
    return done;
}

static int port_read(link_port_t p, uint8_t *buf, size_t capacity, TickType_t wait) {
    if (p == LINK_UART) {
        /* What is there as soon as anything is, as USB does: asking the UART
         * driver for `capacity` bytes waits out `wait` for a short command,
         * 20 ms on every RotorHazard request. */
        int n = uart_read_bytes(HOST_UART, buf, 1, wait);
        if (n <= 0) return n;
        size_t more = 0;
        uart_get_buffered_data_len(HOST_UART, &more);
        if (more > capacity - 1) more = capacity - 1;
        if (more) {
            int m = uart_read_bytes(HOST_UART, buf + 1, more, 0);
            if (m > 0) n += m;
        }
        return n;
    }
    return usb_serial_jtag_read_bytes(buf, capacity, wait);
}

static int serial_read(uint8_t *buf, size_t capacity, uint32_t timeout_ms) {
    /* Input on the other port makes it the host: what was queued for the old
     * one is dropped. It waits on the active port, so the switch takes up to
     * one call's timeout. */
    link_port_t other = port == LINK_UART ? LINK_USB : LINK_UART;
    int n = port_read(other, buf, capacity, 0);
    if (n > 0) {
        port = other;
        link_flush();
        return n;
    }
    return port_read(port, buf, capacity, timeout_ms == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms));
}

static link_port_t serial_port(void) { return port; }

static const link_transport_t serial = {
    .write = serial_write,
    .read = serial_read,
    .port = serial_port,
    .queue_bytes = LINK_QUEUE_BYTES,
    .task_priority = 5,
    .task_stack = 4096,
};

void link_serial_init(void) {
    usb_serial_jtag_driver_config_t cfg = {.tx_buffer_size = LINK_USB_TX_BYTES, .rx_buffer_size = LINK_RX_BYTES};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&cfg));
    /* 8N1, no TX ring (the queue is the buffer), no event queue. */
    uart_config_t u = {.baud_rate = HOST_UART_BAUD, .data_bits = UART_DATA_8_BITS, .parity = UART_PARITY_DISABLE,
                       .stop_bits = UART_STOP_BITS_1, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT};
    ESP_ERROR_CHECK(uart_driver_install(HOST_UART, LINK_RX_BYTES, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(HOST_UART, &u));
    link_start(&serial);
}
