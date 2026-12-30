/* The ESP32-C5 boards (ESP32-C5HR8, 8 MB PSRAM, native USB Serial/JTAG):
 * complete widscan58s, the scanner in the same image (WS_HOSTLINK=local)
 * and the touchscreen its main output. One image: a 240x320 ST7789 on SPI
 * with an XPT2046 on the same bus or a CST816D on I2C; the pins and the
 * rest that differs come from g_hw (hw.h, boards/<name>.json).
 * See board.h. GPL-3.0-or-later. */
#pragma once
#include "hw.h"

#define BOARD_NAME g_hw.name

#define LCD_W 320
#define LCD_H 240
#define LCD_DRIVER_ST7789 1
#define LCD_ALIGN 1
#define LCD_ROTATION (g_hw.lcd_rot270 ? 270 : 90)
#define LCD_PCLK_HZ g_hw.lcd_pclk_hz
#define LCD_PIN_SCLK g_hw.lcd_sclk
#define LCD_PIN_MOSI g_hw.lcd_mosi
#define LCD_PIN_MISO g_hw.lcd_miso
#define LCD_PIN_CS g_hw.lcd_cs
#define LCD_PIN_DC g_hw.lcd_dc
#define LCD_PANEL_BGR g_hw.lcd_bgr
#define LCD_PANEL_INVERT g_hw.lcd_invert

#define BL_GPIO g_hw.backlight
#define BL_PWM_HZ 5000
#define BUTTON_GPIO g_hw.button

/* Both drivers, picked at boot (touch.c). */
#define TOUCH_DRIVER_XPT2046 1
#define TOUCH_DRIVER_CST816D 1
#define TOUCH_IS_XPT2046 (g_hw.touch == HW_TOUCH_XPT2046)
#define TOUCH_SPI_HOST SPI2_HOST
#define TOUCH_BUS_SHARED 1
#define TOUCH_PIN_CS g_hw.touch_cs
#define TOUCH_PIN_SDA g_hw.touch_sda
#define TOUCH_PIN_SCL g_hw.touch_scl
#define TOUCH_I2C_ADDR g_hw.touch_addr
#define TOUCH_CAL_AT_BOOT g_hw.touch_cal_at_boot

/* Two 320x14 RGB565 buffers in internal DMA RAM: the C5's internal heap
 * has to carry the scanner too. LVGL's objects and the display's
 * zero-initialized state go to PSRAM (sdkconfig.defaults.esp32c5,
 * display_extram.lf). */
#define LV_BUF_ROWS 14
#define LV_BUF_ROWS_LOW 14

#define CONSOLE_USB_JTAG 1
/* Above the scanner (4) and the UI: the scan task is always runnable, and
 * console commands must still arrive promptly. */
#define CONSOLE_TASK_PRIO 5

/* Lap callouts, where the board has a speaker amplifier: I2S PDM (no DAC).
 * Above the scanner too. */
#define BOARD_HAS_AUDIO 1
#define AUDIO_GPIO g_hw.audio
#define AUDIO_TASK_PRIO 5
#define BOARD_HAS_RID 0
#define BOARD_HAS_PASSTHRU 0
