/* NiceMCU-C5E-DEV_2.8IPS V1.0 ("NiceMCU C5 2.8IPS"): ESP32-C5HR8
 * (8 MB flash, 8 MB PSRAM), 2.8" 240x320 IPS ST7789 on SPI, CST816D
 * capacitive touch on I2C (0x15), backlight on GPIO25, native USB
 * Serial/JTAG. The board is a complete widscan58: the scanner runs on the
 * same C5 (WS_LOCAL_HOST) and this panel is its main output.
 * See board.h. GPL-3.0-or-later. */
#pragma once

#define BOARD_NAME "NiceMCU C5 2.8IPS (ESP32-C5)"

#define LCD_W 320
#define LCD_H 240
#define LCD_DRIVER_ST7789 1
#define LCD_ALIGN 1
/* The plug-in panel's ribbon and USB-C ports are on the short edge: turn
 * the panel 90 degrees (MADCTL MY|MV) so they are on the right. */
#define LCD_ROTATION 90
/* Setup and pixel clock. The ST7789's serial write cycle is specified to
 * 62.5 MHz; 40 MHz is the vendor demo's rate and leaves headroom. */
#ifndef LCD_PCLK_HZ
#define LCD_PCLK_HZ 40000000
#endif
#define LCD_PIN_SCLK 6
#define LCD_PIN_MOSI 7
#define LCD_PIN_CS 5
#define LCD_PIN_DC 4
#define LCD_PANEL_BGR 0
#define LCD_PANEL_INVERT 1
/* Tied to the chip's EN: no reset pin, and the panel only resets at
 * power-up. */

#define BL_GPIO 25
#define BL_PWM_HZ 5000

#define TOUCH_DRIVER_CST816D 1
#define TOUCH_PIN_SDA 24
#define TOUCH_PIN_SCL 23
/* Not used: the driver polls the controller at LVGL's read period. */
#define TOUCH_PIN_INT 1
#define TOUCH_I2C_ADDR 0x15

/* Two 320x12 RGB565 buffers (15 KB) in internal DMA RAM: the C5's internal
 * heap has to carry the scanner too. LVGL's object heap goes to PSRAM
 * (sdkconfig.defaults.esp32c5). */
#define LV_BUF_ROWS 12
#define LV_BUF_ROWS_LOW 12

/* No UART link: the scanner is in this image (WS_LOCAL_HOST). Kept for the
 * board interface. */
#define LINK_UART_PORT UART_NUM_0
#define LINK_TX_GPIO -1
#define LINK_RX_GPIO -1

#define CONSOLE_USB_JTAG 1

#define BOARD_HAS_AUDIO 0
#define BOARD_HAS_RID 0
#define BOARD_HAS_PASSTHRU 0
#define BOARD_HAS_LCD_TEST 0

/* The scanner's own radio is the receiver: no second C5 over a UART. */
#define BOARD_LOCAL_HOST 1

/* Big, rarely read state (the model, lap history, panorama columns and the
 * waterfall) in PSRAM: below the C5's fixed 128 KB RF capture bank there is
 * only ~18 KB of internal static RAM left after the scanner. */
#define BIG_RAM __attribute__((section(".ext_ram.bss")))
