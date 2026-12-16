/* The scanner's boot (widscan58.h). Order follows esp-sdr's receivers.
 * GPL-3.0-or-later. */
#include "widscan58.h"

#include "commands.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "gpio_out.h"
#include "radio.h"
#include "rh.h"
#include "scanner.h"

#define STEP(x)                                                                                          \
    do {                                                                                                 \
        esp_err_t err_ = (x);                                                                            \
        if (err_ != ESP_OK) {                                                                            \
            *failed_step = #x;                                                                           \
            return err_;                                                                                 \
        }                                                                                                \
    } while (0)

static esp_err_t event_loop(void) {
    /* Another part of the image may have made it already. */
    esp_err_t e = esp_event_loop_create_default();
    return e == ESP_ERR_INVALID_STATE ? ESP_OK : e;
}

esp_err_t widscan58_boot(const char **failed_step) {
    /* The saved board outputs (e.g. an antenna switch), before the radio; and
     * the UART's pins, once its driver has the line idle. */
    gpio_out_init();
    STEP(event_loop());
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    STEP(esp_wifi_init(&cfg));
    STEP(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    STEP(esp_wifi_set_mode(WIFI_MODE_NULL));
    STEP(esp_wifi_start());
    STEP(esp_wifi_set_ps(WIFI_PS_NONE));
    STEP(esp_wifi_set_promiscuous(true));
    STEP(esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE));
    STEP(radio_init());
    STEP(rh_init()); /* before the scanner can feed seats */
    STEP(scanner_init());
    commands_task_start(); /* silent from here on until a host speaks (commands.c) */
    return ESP_OK;
}
