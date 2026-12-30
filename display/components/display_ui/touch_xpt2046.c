/* TOUCH_DRIVER_XPT2046: resistive touch, on its own SPI bus (the CYD's
 * SPI3) or sharing the panel's bus (the NM-CYD-C5's SPI2). The read
 * sequence is the XPT2046_Touchscreen library's; the default calibration
 * is the CYD's, and a per-board calibration can replace it (touch_cal.c,
 * the console's "touchcal" command) and is stored in NVS.
 * GPL-3.0-or-later. */
#include "touch.h"
#include "touch_xpt2046.h"

#include "lcd.h"

#if TOUCH_DRIVER_XPT2046
#include <string.h>

#include "driver/spi_master.h"
#include "esp_log.h"
#include "nvs.h"

#define PIN_CLK TOUCH_PIN_CLK
#define PIN_MOSI TOUCH_PIN_MOSI
#define PIN_MISO TOUCH_PIN_MISO
#define PIN_CS TOUCH_PIN_CS
#ifndef TOUCH_SPI_HOST
#define TOUCH_SPI_HOST SPI3_HOST
#endif
#ifndef TOUCH_BUS_SHARED
#define TOUCH_BUS_SHARED 0 /* the LCD driver initialised it */
#endif
#ifndef TOUCH_RAW_X0
#define TOUCH_RAW_X0 250
#endif
#ifndef TOUCH_RAW_X1
#define TOUCH_RAW_X1 3850
#endif
#ifndef TOUCH_RAW_Y0
#define TOUCH_RAW_Y0 220
#endif
#ifndef TOUCH_RAW_Y1
#define TOUCH_RAW_Y1 3850
#endif
#define Z_THRESHOLD 300
#define MAX_SPREAD 64 /* raw units (~5 px) between the two closest readings */
#define CAL_MAGIC 0x57494354u /* "WICT" */
#define NVS_NAMESPACE "touch"

typedef struct {
    uint32_t magic;
    float c[6]; /* x = c0*px + c1*py + c2; y = c3*px + c4*py + c5 */
} cal_nvs_t;

static const char *TAG = "touch";
static spi_device_handle_t dev;
static bool have_cal;
static float cal[6];

static void init(void) {
#if !TOUCH_BUS_SHARED
    spi_bus_config_t bus = {
        .sclk_io_num = PIN_CLK,
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = PIN_MISO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(TOUCH_SPI_HOST, &bus, SPI_DMA_DISABLED));
#endif
    spi_device_interface_config_t cfg = {
        .clock_speed_hz = 2000000,
        .mode = 0,
        .spics_io_num = PIN_CS,
        .queue_size = 1,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(TOUCH_SPI_HOST, &cfg, &dev));

    nvs_handle_t h;
    cal_nvs_t cv;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(cv);
        if (nvs_get_blob(h, "cal", &cv, &len) == ESP_OK && len == sizeof(cv) && cv.magic == CAL_MAGIC) {
            memcpy(cal, cv.c, sizeof(cal));
            have_cal = true;
        }
        nvs_close(h);
    }
    ESP_LOGI(TAG, "XPT2046 on SPI%d (CS %d), %s calibration", (int)TOUCH_SPI_HOST, PIN_CS,
             have_cal ? "stored" : "default");
}

/* The average of the two closest of three readings; -1 if even those
 * disagree. */
static int best_two(int a, int b, int c) {
    int ab = a > b ? a - b : b - a, ac = a > c ? a - c : c - a, bc = b > c ? b - c : c - b;
    if (ab <= ac && ab <= bc) return ab > MAX_SPREAD ? -1 : (a + b) / 2;
    if (ac <= ab && ac <= bc) return ac > MAX_SPREAD ? -1 : (a + c) / 2;
    return bc > MAX_SPREAD ? -1 : (b + c) / 2;
}

bool touch_read_raw(int *px, int *py) {
    /* Each 16-bit slot returns the previous command's 12-bit result. */
    static const uint8_t tx[19] = {0xB1, 0, 0xC1, 0, 0x91, 0, 0x91, 0, 0xD1, 0,
                                   0x91, 0, 0xD1, 0, 0x91, 0, 0xD0, 0, 0};
    uint8_t rx[19];
    spi_transaction_t t = {.length = 8 * sizeof(tx), .tx_buffer = tx, .rx_buffer = rx};
    if (spi_device_polling_transmit(dev, &t) != ESP_OK) return false;
    int w[9];
    for (int j = 0; j < 9; j++) w[j] = (rx[1 + 2 * j] << 8 | rx[2 + 2 * j]) >> 3;
    int z = w[0] + 4095 - w[1];
    if (z < Z_THRESHOLD) return false;
    int x = best_two(w[3], w[5], w[7]), y = best_two(w[4], w[6], w[8]);
    if (x < 0 || y < 0) return false;
    *px = x;
    *py = y;
    return true;
}

static int clamp_i(int v, int hi) { return v < 0 ? 0 : v > hi ? hi : v; }

static int map(int v, int r0, int r1, int out) {
    if (v < r0) v = r0;
    if (v > r1) v = r1;
    return (v - r0) * (out - 1) / (r1 - r0);
}

static touch_t read_point(int *x, int *y) {
    int px, py;
    if (!touch_read_raw(&px, &py)) return TOUCH_NONE;
    if (have_cal) {
        *x = clamp_i((int)(cal[0] * px + cal[1] * py + cal[2] + 0.5f), LCD_W - 1);
        *y = clamp_i((int)(cal[3] * px + cal[4] * py + cal[5] + 0.5f), LCD_H - 1);
    } else {
        *x = map(px, TOUCH_RAW_X0, TOUCH_RAW_X1, LCD_W);
        *y = map(py, TOUCH_RAW_Y0, TOUCH_RAW_Y1, LCD_H);
    }
    return TOUCH_OK;
}

bool touch_has_calibration(void) { return have_cal; }

void touch_set_calibration(const float c[6]) {
    memcpy(cal, c, sizeof(cal));
    have_cal = true;
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        cal_nvs_t cv = {.magic = CAL_MAGIC};
        memcpy(cv.c, cal, sizeof(cal));
        nvs_set_blob(h, "cal", &cv, sizeof(cv));
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "calibration: x=%.5f*px%+.5f*py%+.3f y=%.5f*px%+.5f*py%+.3f", (double)cal[0],
             (double)cal[1], (double)cal[2], (double)cal[3], (double)cal[4], (double)cal[5]);
}

const touch_driver_t touch_xpt2046 = {init, read_point};
#endif /* TOUCH_DRIVER_XPT2046 */
