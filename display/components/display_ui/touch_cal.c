/* On-screen touch calibration for the XPT2046 boards: four crosshairs
 * INSET px inside the corners; the raw readings give the affine that maps
 * the panel to the display, stored in NVS (touch_xpt2046.c reads it at
 * boot). It runs on the UI task, on a screen of its own that it refreshes
 * itself (LVGL's timers and input stay stopped meanwhile): from the
 * console, "touchcal" (debug.c), and at boot on boards without usable
 * default ranges (TOUCH_CAL_AT_BOOT) until one is stored.
 * GPL-3.0-or-later. */
#include "touch_cal.h"

#include "board.h"
#include "esp_log.h"

static const char *TAG = "touchcal";

#if TOUCH_DRIVER_XPT2046
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lcd.h"
#include "settings.h"
#include "lvgl.h"
#include "theme.h"
#include "touch_xpt2046.h"

#define N 4
#define INSET 30 /* px from each edge to the crosshair's centre */
#define ARM 20   /* crosshair: 2 * ARM + 1 px across, 5 px thick */
#define RELEASE_MS 100
#define MAX_ERR_PX 12 /* a point further than this from the fit: a bad tap */
/* Raw units: the crosshairs are 2000-3000 apart on these panels, so a
 * reading this close to an earlier point is that point again (a stylus's
 * double tap, a bounce). */
#define MIN_APART_RAW 500
static const int tx[N] = {INSET, LCD_W - INSET, INSET, LCD_W - INSET};
static const int ty[N] = {INSET, INSET, LCD_H - INSET, LCD_H - INSET};

static void wait_ms(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }

static lv_obj_t *bar(lv_obj_t *parent, int w, int h) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, TH_INK, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

static struct {
    lv_obj_t *scr, *h, *v, *step, *note;
} S;

static void build(void) {
    S.scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(S.scr);
    lv_obj_set_style_bg_color(S.scr, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(S.scr, LV_OPA_COVER, 0);
    lv_obj_t *title = lv_label_create(S.scr);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, TH_INK, 0);
    lv_label_set_text(title, "Touch calibration");
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -30);
    S.step = lv_label_create(S.scr);
    lv_obj_set_style_text_font(S.step, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(S.step, TH_INK2, 0);
    lv_obj_set_style_text_align(S.step, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(S.step, LV_ALIGN_CENTER, 0, 4);
    S.note = lv_label_create(S.scr);
    lv_obj_set_style_text_font(S.note, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(S.note, TH_WARNING, 0);
    lv_label_set_text(S.note, "");
    lv_obj_align(S.note, LV_ALIGN_CENTER, 0, 40);
    S.h = bar(S.scr, 2 * ARM + 1, 5);
    S.v = bar(S.scr, 5, 2 * ARM + 1);
}

static void show_point(int i) {
    lv_obj_set_pos(S.h, tx[i] - ARM, ty[i] - 2);
    lv_obj_set_pos(S.v, tx[i] - 2, ty[i] - ARM);
    char t[64];
    snprintf(t, sizeof(t), "Tap the centre of the cross\n(%d of %d)", i + 1, N);
    lv_label_set_text(S.step, t);
    lv_obj_align(S.step, LV_ALIGN_CENTER, 0, 4);
    lv_refr_now(NULL);
}

/* A release is RELEASE_MS without a reading: the panel drops out for a
 * reading or two mid-press, and the rest of that press would count as the
 * next point. */
static void wait_release(void) {
    int x, y;
    for (int idle = 0; idle < RELEASE_MS / 10;) {
        idle = touch_read_raw(&x, &y) ? 0 : idle + 1;
        wait_ms(10);
    }
}

/* Wait for a fresh press, average eight readings, then wait for release
 * (so the UI does not get the last one as a tap). */
static void read_point(int *px, int *py) {
    int x, y;
    wait_release();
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
    wait_release();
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

/* One pass over the four points; false if they give no calibration. */
static bool calibrate(void) {
    int rx[N], ry[N];
    ESP_LOGI(TAG, "tap the four crosshairs, %d px inside each corner", INSET);
    for (int i = 0; i < N; i++) {
        show_point(i);
        for (;;) {
            read_point(&rx[i], &ry[i]);
            int j = 0;
            while (j < i && (abs(rx[i] - rx[j]) > MIN_APART_RAW || abs(ry[i] - ry[j]) > MIN_APART_RAW)) j++;
            if (j == i) break;
            ESP_LOGW(TAG, "point %d: raw %d,%d is point %d again (a double tap): ignored", i + 1, rx[i], ry[i], j + 1);
            lv_label_set_text(S.note, "Double tap ignored");
            lv_refr_now(NULL);
        }
        lv_label_set_text(S.note, "");
        ESP_LOGI(TAG, "point %d (%d,%d): raw %d,%d", i + 1, tx[i], ty[i], rx[i], ry[i]);
    }

    /* Least squares: screen = c0*raw_x + c1*raw_y + c2 (and c3..c5 for y). */
    /* touch_read's points are in the board's own landscape: with the
     * display turned, the crosshairs were at the opposite points of it. */
    int sx[N], sy[N];
    for (int i = 0; i < N; i++) {
        sx[i] = g_set.rotate ? LCD_W - 1 - tx[i] : tx[i];
        sy[i] = g_set.rotate ? LCD_H - 1 - ty[i] : ty[i];
    }
    double ata[3][3] = {{0}}, atb[3] = {0}, atc[3] = {0};
    for (int i = 0; i < N; i++) {
        double r[3] = {rx[i], ry[i], 1};
        for (int a = 0; a < 3; a++) {
            for (int b = 0; b < 3; b++) ata[a][b] += r[a] * r[b];
            atb[a] += r[a] * sx[i];
            atc[a] += r[a] * sy[i];
        }
    }
    double cx[3], cy[3], ata2[3][3];
    memcpy(ata2, ata, sizeof(ata));
    if (!solve3(ata, atb, cx) || !solve3(ata2, atc, cy)) {
        ESP_LOGE(TAG, "singular calibration");
        return false;
    }
    /* Four points, three unknowns per axis: a mistaken tap shows. */
    for (int i = 0; i < N; i++) {
        double ex = cx[0] * rx[i] + cx[1] * ry[i] + cx[2] - sx[i];
        double ey = cy[0] * rx[i] + cy[1] * ry[i] + cy[2] - sy[i];
        if (ex * ex + ey * ey > MAX_ERR_PX * MAX_ERR_PX) {
            ESP_LOGE(TAG, "point %d is %.0f,%.0f px off the fit: a bad tap", i + 1, ex, ey);
            return false;
        }
    }
    float c[6] = {(float)cx[0], (float)cx[1], (float)cx[2], (float)cy[0], (float)cy[1], (float)cy[2]};
    touch_set_calibration(c);
    return true;
}

/* The calibration screen in place of the UI's, until it ends; then the
 * UI's screen back, redrawn whole. */
static bool run(bool retry) {
    lv_obj_t *prev = lv_scr_act();
    build();
    lv_scr_load(S.scr);
    lv_refr_now(NULL);
    lcd_backlight(true); /* at boot the UI's first frame is still to come */
    bool ok;
    while (!(ok = calibrate()) && retry) lv_label_set_text(S.note, "That did not work: again, please");
    lv_obj_add_flag(S.h, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(S.v, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(S.step, ok ? "Done" : "That did not work: the old calibration stays");
    lv_obj_align(S.step, LV_ALIGN_CENTER, 0, 4);
    lv_label_set_text(S.note, "");
    lv_obj_set_style_bg_color(S.scr, ok ? TH_GOOD : TH_CRITICAL, 0);
    lv_refr_now(NULL);
    wait_ms(ok ? 600 : 1500);
    lv_scr_load(prev);
    lv_obj_del(S.scr);
    lv_obj_invalidate(lv_scr_act());
    return true;
}

bool touch_cal_run(void) {
    if (TOUCH_IS_XPT2046) return run(false);
    ESP_LOGI(TAG, "not for this touch controller");
    return false;
}

bool touch_cal_boot(void) {
    if (!TOUCH_CAL_AT_BOOT || touch_has_calibration()) return false;
    ESP_LOGI(TAG, "no stored calibration: calibrating");
    return run(true);
}
#else /* no calibration for this touch driver */
bool touch_cal_run(void) {
    ESP_LOGI(TAG, "not in this build");
    return false;
}
bool touch_cal_boot(void) { return false; }
#endif /* TOUCH_DRIVER_XPT2046 */
