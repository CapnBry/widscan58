/* LCD_DRIVER_ST7789: the NiceMCU C5 2.8IPS panel (ST7789P3, 240x320 IPS)
 * on esp_lcd's SPI panel IO, set up as Adafruit_ST7789 does (the vendor
 * demo's library) and turned to landscape with MADCTL MY|MV (rotation 1:
 * the panel's short edge with the USB-C ports on the right). Each board
 * picks its inversion and colour order (LCD_PANEL_INVERT/BGR): the
 * NiceMCU has INVON on, the NM-CYD-C5 inversion off; both RGB.
 * GPL-3.0-or-later.
 *
 * MISO is the board's (the NM-CYD-C5 shares it with its XPT2046; the
 * NiceMCU has none). No reset line: the panel's reset is the chip's EN.
 * Each lcd_draw is CASET + PASET (polled) then the pixels as
 * queued DMA. esp_lcd waits for the queued pixels before the next command,
 * so a draw only blocks while the previous one is still on the wire. */
#include "lcd.h"

#if LCD_DRIVER_ST7789
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define PIN_SCLK LCD_PIN_SCLK
#define PIN_MOSI LCD_PIN_MOSI
#ifdef LCD_PIN_MISO
#define PIN_MISO LCD_PIN_MISO
#else
#define PIN_MISO -1
#endif
#define PIN_CS LCD_PIN_CS
#define PIN_DC LCD_PIN_DC
#define HOST SPI2_HOST

/* Adafruit's generic ST7789 init then setRotation(1), for a 240x320
 * panel with no offsets. INVON is part of the vendor's init (Adafruit's
 * generic_st7789 table). */
#ifndef LCD_PANEL_BGR
#define LCD_PANEL_BGR 0
#endif
#ifndef LCD_PANEL_INVERT
#define LCD_PANEL_INVERT 1
#endif
#if LCD_ROTATION == 90
#define MADCTL_LANDSCAPE (0xA0 | (LCD_PANEL_BGR ? 0x08 : 0)) /* MY | MV */
#elif LCD_ROTATION == 270
#define MADCTL_LANDSCAPE (0x60 | (LCD_PANEL_BGR ? 0x08 : 0)) /* MX | MV */
#else
#error "LCD_ROTATION must be 90 or 270 on this panel (hardware landscape)"
#endif

static const char *TAG = "lcd";
static esp_lcd_panel_io_handle_t io;
static lcd_done_cb_t done_cb;
static void *done_arg;
volatile uint32_t lcd_bytes, lcd_rects;

static bool IRAM_ATTR on_done(esp_lcd_panel_io_handle_t h, esp_lcd_panel_io_event_data_t *e, void *ctx) {
    if (done_cb) done_cb(done_arg);
    return false;
}

static uint32_t cur_pclk;

static void io_open(uint32_t pclk_hz) {
    cur_pclk = pclk_hz;
    esp_lcd_panel_io_spi_config_t cfg = {
        .cs_gpio_num = PIN_CS,
        .dc_gpio_num = PIN_DC,
        .spi_mode = 0,
        .pclk_hz = pclk_hz,
        .trans_queue_depth = 4,
        .on_color_trans_done = on_done,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)HOST, &cfg, &io));
}

static void cmd(uint8_t c, const uint8_t *d, size_t n) { ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(io, c, d, n)); }
#define CMD(c, ...)                                   \
    do {                                              \
        static const uint8_t d_[] = {__VA_ARGS__};    \
        cmd(c, d_, sizeof(d_));                       \
    } while (0)

static void panel_init(void) {
    cmd(0x01, NULL, 0); /* SWRESET */
    vTaskDelay(pdMS_TO_TICKS(150));
    cmd(0x11, NULL, 0); /* SLPOUT */
    vTaskDelay(pdMS_TO_TICKS(10));
    CMD(0x3A, 0x55);    /* COLMOD: 16-bit */
    vTaskDelay(pdMS_TO_TICKS(10));
    CMD(0x36, MADCTL_LANDSCAPE);
    CMD(0x2A, 0x00, 0x00, 0x00, 0xEF); /* CASET 0..239 */
    CMD(0x2B, 0x00, 0x00, 0x01, 0x3F); /* RASET 0..319 */
    if (LCD_PANEL_INVERT) {
        CMD(0x21); /* INVON */
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    cmd(0x13, NULL, 0); /* NORON */
    vTaskDelay(pdMS_TO_TICKS(10));
    cmd(0x29, NULL, 0); /* DISPON */
    vTaskDelay(pdMS_TO_TICKS(10));
}

void lcd_init(uint32_t pclk_hz, size_t max_px, lcd_done_cb_t done, void *arg) {
    done_cb = done;
    done_arg = arg;
    backlight_init(); /* off */
    spi_bus_config_t bus = {
        .sclk_io_num = PIN_SCLK,
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = PIN_MISO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = (int)(max_px * 2),
    };
    ESP_ERROR_CHECK(spi_bus_initialize(HOST, &bus, SPI_DMA_CH_AUTO));
    io_open(pclk_hz);
    panel_init();
    ESP_LOGI(TAG, "ST7789 at %u kHz, %dx%d landscape (MADCTL %02x, inversion %d)", (unsigned)(pclk_hz / 1000),
             LCD_W, LCD_H, MADCTL_LANDSCAPE, LCD_PANEL_INVERT);
}

void lcd_rotate(bool on) {
    uint8_t madctl = MADCTL_LANDSCAPE ^ (on ? 0xC0 : 0); /* MY and MX the other way */
    cmd(0x36, &madctl, 1);                               /* waits for the previous pixels */
}

void lcd_draw(int x1, int y1, int x2, int y2, const void *px) {
    uint8_t ca[4] = {x1 >> 8, x1 & 0xFF, x2 >> 8, x2 & 0xFF};
    uint8_t ra[4] = {y1 >> 8, y1 & 0xFF, y2 >> 8, y2 & 0xFF};
    cmd(0x2A, ca, 4);
    cmd(0x2B, ra, 4);
    size_t n = (size_t)(x2 - x1 + 1) * (y2 - y1 + 1) * 2;
    lcd_bytes += n;
    lcd_rects++;
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_color(io, 0x2C, px, n));
}

/* The panel has no MISO. Debug only: zeros. */
void lcd_peek(int x, int y, int n, uint8_t *g6, uint8_t *b5) {
    memset(g6, 0, (size_t)n);
    memset(b5, 0, (size_t)n);
}

void lcd_reopen(void) {
    vTaskDelay(pdMS_TO_TICKS(40));
    esp_lcd_panel_io_del(io);
    io_open(cur_pclk);
}

#endif /* LCD_DRIVER_ST7789 */
