/* Widscan58 display: an ESP32 display board (board.h: the CYD, the
 * ES3C35P) showing a widscan58 over its UART, with the web UI's monitor,
 * lap timer and power meter modes cut down to a small screen, and (CYD)
 * a RemoteID receiver on its own radios.
 * GPL-3.0-or-later. */
#include "audio.h"
#include "board.h"
#include "button.h"
#include "debug.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host.h"
#include "lap_ui.h"
#include "lcd.h"
#include "hostlink.h"
#include "lvgl.h"
#include "lvport.h"
#include "model.h"
#include "pano.h"
#include "passthru.h"
#include "rid_radio.h"
#include "settings.h"
#include "touch_cal.h"
#include "ui.h"

static const char *TAG = "main";

#define LOOP_MS 8
#define STATS_MS 2000

static void ui_task(void *arg) {
    touch_cal_boot(); /* a board that needs it and has no calibration yet */
    uint32_t t_stats = now_ms(), frames = 0, prev_bytes = 0, prev_rects = 0, prev_flush = 0, prev_polls = 0;
    pano_stats_t prev = pano_stats;
    uint64_t upd_us = 0, refr_us = 0;
    uint32_t refr_max = 0;
    bool lit = false;
    for (;;) {
        debug_poll();
        button_poll();
        int64_t t0 = esp_timer_get_time();
        ui_update();
        int64_t t1 = esp_timer_get_time();
        lv_refr_now(NULL); /* what ui_update invalidated, now */
        int64_t t2 = esp_timer_get_time();
        lvport_tick();     /* input, timers, anything else invalidated */
        if (!lit) {        /* the first frame is out: no flash of garbage */
            lcd_backlight(true);
            lit = true;
        }
        upd_us += t1 - t0;
        refr_us += t2 - t1;
        if (t2 - t1 > refr_max) refr_max = (uint32_t)(t2 - t1);
        frames++;
        uint32_t t = now_ms();
        if (t - t_stats >= STATS_MS) {
            float dt = (t - t_stats) / 1000.0f;
            uint32_t b = lcd_bytes, r = lcd_rects, fl = lvport_flush_us;
            ESP_LOGI(TAG,
                     "pano %.1f fps, %.1f rects/frame, %.0f kpx/s | lcd %.0f KB/s %.0f draws/s, waited %.1f%% | "
                     "wf %.1f rows/s | loop: update %.2f ms, refresh %.2f ms (max %.1f) | link %u frames %.1f KB/s | "
                     "lap poll %u ms, %u polls | heap %u (min %u)",
                     (pano_stats.updates - prev.updates) / dt,
                     pano_stats.updates == prev.updates ? 0.0f
                                                        : (float)(pano_stats.rects - prev.rects) / (pano_stats.updates - prev.updates),
                     (pano_stats.px - prev.px) / dt / 1000, (b - prev_bytes) / dt / 1024, (r - prev_rects) / dt,
                     (fl - prev_flush) / dt / 1e4, (pano_stats.wf_rows - prev.wf_rows) / dt, upd_us / 1000.0 / frames,
                     refr_us / 1000.0 / frames, refr_max / 1000.0, (unsigned)M.frames, M.bytes / dt / 1024,
                     (unsigned)L.loop_ms, (unsigned)(L.polls - prev_polls),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
            M.frames = M.bytes = 0;
            prev_polls = L.polls;
            prev = pano_stats;
            prev_bytes = b;
            prev_rects = r;
            prev_flush = fl;
            upd_us = refr_us = 0;
            refr_max = 0;
            frames = 0;
            t_stats = t;
        }
        /* Monitor mode: passes after the scan's rotations, each with the
         * whole band; lap timer mode keeps the scan's samples even. */
        bool sync = host_state() == HOST_READY && host_mode() == MODE_MONITOR;
        while (!hostlink_ui_next(LOOP_MS, sync, lvport_touching())) lvport_input();
    }
}

void app_main(void) {
    if (hostlink_has_passthru() && passthru_requested()) {
        hostlink_passthru_run(); /* does not return */
    }
    debug_init(); /* first: the console's clock (debug.c) */
#if BOARD_C5
    hw_load();
#endif
    ESP_LOGI(TAG, "%s, %dx%d", BOARD_NAME, LCD_W, LCD_H);
    settings_load();
    rid_radio_init(); /* first: frees the controller's Classic memory; radios
                       * off until the UI starts them (rid_poll) */
    rid_radio_config(g_set.rid_ble_pct, g_set.rid_lock);
    model_init();
    lap_ui_init();
    audio_init();
    lcd_brightness(g_set.backlight); /* applied once lcd_init (lvport) lights it */
    lvport_init();
    button_init();
    ui_init();
    hostlink_init(); /* before the host task sends anything */
    host_init();
    ESP_LOGI(TAG, "up, heap %u (largest %u)", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
#if CONFIG_FREERTOS_NUMBER_OF_CORES == 1
    /* Single core (the C5 boards): the UI runs on this task, whose 8 KB
     * stack (CONFIG_ESP_MAIN_TASK_STACK_SIZE) would otherwise sit unused
     * while a second one is taken from the scanner's internal heap. */
    vTaskPrioritySet(NULL, 4);
    /* The local scanner's scan task rarely yields (firmware/src/main.c):
     * start it last, at the UI's priority. */
    hostlink_start();
    ui_task(NULL); /* does not return */
#else
    /* The UI on the last core (core 1), the main task being on core 0. */
    if (xTaskCreatePinnedToCore(ui_task, "ui", 8192, NULL, 4, NULL, portNUM_PROCESSORS - 1) != pdPASS)
        ESP_LOGE(TAG, "ui task: no memory");
    hostlink_start();
#endif
}
