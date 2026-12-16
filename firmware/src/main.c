/* Widscan58: ESP32 FPV channel scanner using the esp-sdr raw I/Q path.
 * GPL-3.0-or-later. The boot steps are in boot.c. */
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "widscan58.h"
#include "link.h"
#include "link_serial.h"
#include "scanner.h"

/* After link_serial_init, report a failed boot step over the link and stay up (an
 * abort would reboot-loop the USB device with nothing printed). */
static void boot_failed(const char *what, esp_err_t err) {
    /* Boot is silent (commands.c), so report only once a host speaks. */
    bool host = false;
    for (;;) {
        /* Nothing else reads the ports; drain them so host writes don't stall. */
        uint8_t sink[64];
        while (link_read(sink, sizeof(sink), 0) > 0) host = true;
        if (host)
            link_printf("ERR boot %s %s heap=%u largest=%u\n", what, esp_err_to_name(err),
                        (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void app_main(void) {
    widscan58_chip_init();
    esp_log_level_set("*", ESP_LOG_NONE);
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        e = nvs_flash_init();
    }
    ESP_ERROR_CHECK(e);
    link_serial_init();
    const char *step;
    if ((e = widscan58_boot(&step)) != ESP_OK) boot_failed(step, e);
    /* Last: the scan task starves main (scanner_start). */
    if ((e = scanner_start()) != ESP_OK) boot_failed("scanner_start()", e);
}
