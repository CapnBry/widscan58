/* The board's push button (button.h). GPL-3.0-or-later. */
#include "button.h"

#include "board.h"

#ifdef BUTTON_GPIO
#include "debounce.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "lcd.h"
#include "model.h"

static debounce_t db;

void button_init(void) {
    if (BUTTON_GPIO < 0) return;
    gpio_config_t c = {.pin_bit_mask = 1ull << BUTTON_GPIO,
                       .mode = GPIO_MODE_INPUT,
                       .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config(&c);
}

void button_poll(void) {
    if (BUTTON_GPIO < 0) return;
    if (debounce_poll(&db, gpio_get_level(BUTTON_GPIO) == 0, now_ms())) {
        lcd_dim(!lcd_dimmed());
        ESP_LOGI("button", "backlight %s", lcd_dimmed() ? "1 %" : "as set");
    }
}
#else
void button_init(void) {}
void button_poll(void) {}
#endif
