/* TOUCH_DRIVER_CST816D: the NiceMCU C5 2.8IPS panel's capacitive controller
 * (CST816D, I2C address 0x15), as the vendor demo reads it:
 *   0x01  gesture, 0x02 finger count, 0x03/0x04 X high/low,
 *   0x05/0x06 Y high/low
 * X and Y are the panel's native portrait coordinates (240x320), turned to
 * the landscape the panel driver sets up (LCD_ROTATION: 90 = MY|MV, the
 * USB-C ports on the right). No reset or interrupt line is used: the
 * controller answers the read while it is awake, and LVGL polls it.
 * GPL-3.0-or-later. */
#include "touch.h"

#include "lcd.h"

#if TOUCH_DRIVER_CST816D
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define REG_TOUCH 0x01
#define GESTURE_NONE 0x00

static const char *TAG = "touch";
static i2c_master_dev_handle_t dev;
static bool ok, down;

void touch_init(void) {
    gpio_config_t g = {.pin_bit_mask = 1ULL << TOUCH_PIN_INT, .mode = GPIO_MODE_INPUT};
    gpio_config(&g); /* not read: the controller's INT pulses per report */
    i2c_master_bus_config_t bc = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = TOUCH_PIN_SDA,
        .scl_io_num = TOUCH_PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bc, &bus));
    i2c_device_config_t dc = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = TOUCH_I2C_ADDR,
        .scl_speed_hz = 400000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dc, &dev));
    vTaskDelay(pdMS_TO_TICKS(50)); /* out of the controller's power-up */
    uint8_t r[6];
    const uint8_t reg = REG_TOUCH;
    ok = i2c_master_transmit_receive(dev, &reg, 1, r, sizeof(r), 50) == ESP_OK;
    if (ok)
        ESP_LOGI(TAG, "CST816D at 0x%02x (gesture %02x, %u fingers)", TOUCH_I2C_ADDR, r[0], r[1]);
    else
        ESP_LOGE(TAG, "no touch controller at 0x%02x", TOUCH_I2C_ADDR);
}

touch_t touch_read(int *x, int *y) {
    if (!ok) return TOUCH_NONE;
    uint8_t r[6];
    const uint8_t reg = REG_TOUCH;
    if (i2c_master_transmit_receive(dev, &reg, 1, r, sizeof(r), 20) != ESP_OK) return TOUCH_BAD;
    if (r[1] == 0) {
        down = false;
        return TOUCH_NONE;
    }
    int px = (r[2] & 0x0F) << 8 | r[3]; /* portrait: 0..239 */
    int py = (r[4] & 0x0F) << 8 | r[5]; /* 0..319 */
    int sx, sy;
#if LCD_ROTATION == 90
    /* MADCTL MY|MV: display x runs down the portrait rows, display y up
     * the portrait columns. */
    sx = py;
    sy = LCD_H - 1 - px;
#else
    sx = LCD_W - 1 - py;
    sy = px;
#endif
    sx = sx < 0 ? 0 : sx >= LCD_W ? LCD_W - 1 : sx;
    sy = sy < 0 ? 0 : sy >= LCD_H ? LCD_H - 1 : sy;
    if (!down) ESP_LOGI(TAG, "press: raw %d,%d -> %d,%d", px, py, sx, sy);
    down = true;
    *x = sx;
    *y = sy;
    return TOUCH_OK;
}
#endif /* TOUCH_DRIVER_CST816D */
