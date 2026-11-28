/* On-screen touch calibration for the XPT2046 boards: four crosshairs
 * 30 px inside the corners; the raw readings give the affine that maps the
 * panel to the display, stored in NVS (touch_xpt2046.c reads it at boot).
 * Run from the console: "touchcal" (debug.c). GPL-3.0-or-later. */
#include "board.h"

#if TOUCH_DRIVER_XPT2046
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lcd.h"
#include "touch.h"
#include "touch_cal.h"

static const char *TAG = "touchcal";
#define N 4
static const int tx[N] = {30, 290, 30, 290};
static const int ty[N] = {30, 30, 210, 210};

static void wait_ms(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }

/* Black (or a colour) in 8-row stripes: the draw buffer is reused, so wait
 * for each stripe's pixels to be out. */
static void fill(uint16_t colour) {
    static uint16_t buf[LCD_W * 8];
    for (int i = 0; i < LCD_W * 8; i++) buf[i] = colour;
    for (int y = 0; y < LCD_H; y += 8) {
        int rows = y + 8 > LCD_H ? LCD_H - y : 8;
        lcd_draw(0, y, LCD_W - 1, y + rows - 1, buf);
        wait_ms(15);
    }
    wait_ms(30);
}

static void crosshair(int cx, int cy) {
    enum { S = 41, C = 20 };
    static uint16_t buf[S * S];
    memset(buf, 0, sizeof(buf));
    for (int i = 0; i < S; i++) {
        for (int w = -2; w <= 2; w++) {
            buf[(C + w) * S + i] = 0xFFFF;
            buf[i * S + C + w] = 0xFFFF;
        }
    }
    lcd_draw(cx - C, cy - C, cx + C, cy + C, buf);
    wait_ms(30);
}

/* Wait for a fresh press, average eight readings, then wait for release. */
static void read_point(int *px, int *py) {
    int x, y;
    while (!touch_read_raw(&x, &y)) wait_ms(10);
    int sx = x, sy = y, n = 1;
    for (int i = 1; i < 8; i++) {
        wait_ms(10);
        if (touch_read_raw(&x, &y)) {
            sx += x;
            sy += y;
            n++;
        }
    }
    *px = sx / n;
    *py = sy / n;
    while (touch_read_raw(&x, &y)) wait_ms(10);
}

static bool solve3(double a[3][3], double b[3], double x[3]) {
    for (int i = 0; i < 3; i++) {
        int p = i;
        for (int r = i + 1; r < 3; r++) {
            double av = a[r][i] < 0 ? -a[r][i] : a[r][i];
            double pv = a[p][i] < 0 ? -a[p][i] : a[p][i];
            if (av > pv) p = r;
        }
        if (a[p][i] == 0) return false;
        if (p != i) {
            for (int c = 0; c < 3; c++) {
                double t = a[i][c];
                a[i][c] = a[p][c];
                a[p][c] = t;
            }
            double t = b[i];
            b[i] = b[p];
            b[p] = t;
        }
        double d = a[i][i];
        for (int c = 0; c < 3; c++) a[i][c] /= d;
        b[i] /= d;
        for (int r = 0; r < 3; r++) {
            if (r == i) continue;
            double f = a[r][i];
            for (int c = 0; c < 3; c++) a[r][c] -= f * a[i][c];
            b[r] -= f * b[i];
        }
    }
    for (int i = 0; i < 3; i++) x[i] = b[i];
    return true;
}

void touch_cal_run(void) {
    int rx[N], ry[N];
    ESP_LOGI(TAG, "tap the four crosshairs, 30 px inside each corner");
    for (int i = 0; i < N; i++) {
        fill(0);
        crosshair(tx[i], ty[i]);
        read_point(&rx[i], &ry[i]);
        ESP_LOGI(TAG, "point %d (%d,%d): raw %d,%d", i + 1, tx[i], ty[i], rx[i], ry[i]);
    }

    /* Least squares: screen = c0*raw_x + c1*raw_y + c2 (and c3..c5 for y). */
    double ata[3][3] = {{0}}, atb[3] = {0}, atc[3] = {0};
    for (int i = 0; i < N; i++) {
        double r[3] = {rx[i], ry[i], 1};
        for (int a = 0; a < 3; a++) {
            for (int b = 0; b < 3; b++) ata[a][b] += r[a] * r[b];
            atb[a] += r[a] * tx[i];
            atc[a] += r[a] * ty[i];
        }
    }
    double cx[3], cy[3], ata2[3][3];
    memcpy(ata2, ata, sizeof(ata));
    if (!solve3(ata, atb, cx) || !solve3(ata2, atc, cy)) {
        ESP_LOGE(TAG, "singular calibration; keeping the old one");
        fill(0xE007);
        wait_ms(400);
        return;
    }
    float c[6] = {(float)cx[0], (float)cx[1], (float)cx[2], (float)cy[0], (float)cy[1], (float)cy[2]};
    touch_set_calibration(c);
    fill(0xE007); /* green: done */
    wait_ms(500);
}
#endif /* TOUCH_DRIVER_XPT2046 */
