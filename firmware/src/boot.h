/* The scanner's boot, shared by main.c and by images that run the scanner
 * next to other code (display/, the single-C5 boards). GPL-3.0-or-later. */
#pragma once
#include "esp_err.h"

/* Chip fix-ups, first thing in app_main (radio/<target>/chip_<target>.c). */
void widscan58_chip_init(void);

/* After nvs_flash_init and link_start: the saved GPIO outputs, the Wi-Fi
 * driver in WIFI_MODE_NULL (it brings up the PHY), the radio, the lap timer
 * seats, the scanner and the command task, in that order. The scan itself
 * starts with scanner_start, last, since the scan task starves lower
 * priority work. On failure, returns the error and sets *failed_step to the
 * failed call as written in boot.c. */
esp_err_t widscan58_boot(const char **failed_step);
