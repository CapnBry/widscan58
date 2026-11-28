/* RockBase IoT NM-CYD-C5 ("Cheap Yellow Display" with an ESP32-C5):
 * ESP32-C5HR8 (16 MB flash, 8 MB PSRAM), 2.8" 240x320 ST7789 on the
 * panel SPI bus (SCLK 6, MOSI 7, MISO 2, CS 23, DC 24, no reset;
 * backlight 25), XPT2046 resistive touch sharing that bus (CS 1), native
 * USB Serial/JTAG. The scanner runs in the same image (WS_LOCAL_HOST) and
 * the touchscreen is its main output, as on the NiceMCU board.
 * See board.h. GPL-3.0-or-later. */
#pragma once

#define BOARD_NAME "NM-CYD-C5 (ESP32-C5, 2.8\" ST7789)"

#define LCD_W 320
#define LCD_H 240
#define LCD_DRIVER_ST7789 1
#define LCD_ROTATION 90
#define LCD_ALIGN 1
/* The vendor TFT_eSPI setup runs the panel at 20 MHz; 40 MHz is the same
 * ST7789 class of panel as the NiceMCU board and keeps the screen quick.
 * -DLCD_PCLK_HZ=20000000 for the vendor's rate. */
#ifndef LCD_PCLK_HZ
#define LCD_PCLK_HZ 40000000
#endif
#define LCD_PIN_SCLK 6
#define LCD_PIN_MOSI 7
#define LCD_PIN_MISO 2 /* shared with the XPT2046 */
#define LCD_PIN_CS 23
#define LCD_PIN_DC 24
/* No reset pin: the panel's reset is the board's EN. */
/* The vendor's TFT_eSPI setup: TFT_INVERSION_OFF and BGR order. */
#define LCD_PANEL_BGR 1
#define LCD_PANEL_INVERT 0

#define BL_GPIO 25
#define BL_PWM_HZ 5000

/* XPT2046 resistive touch on the display's SPI bus (the board's fitted
 * touch; the CST820/I2C path was a false lead). The LCD driver initialises
 * SPI2; this driver only adds the touch device (CS 1). */
#define TOUCH_DRIVER_XPT2046 1
#define TOUCH_SPI_HOST SPI2_HOST
#define TOUCH_BUS_SHARED 1
#define TOUCH_PIN_CLK 6
#define TOUCH_PIN_MOSI 7
#define TOUCH_PIN_MISO 2
#define TOUCH_PIN_CS 1

/* Two 320x12 RGB565 buffers in internal DMA RAM; LVGL's objects and the
 * display's zero-initialized state go to PSRAM (see sdkconfig/display_extram). */
#define LV_BUF_ROWS 12
#define LV_BUF_ROWS_LOW 12

/* No UART link: the scanner is in this image (WS_LOCAL_HOST). Kept for the
 * board interface. */
#define LINK_UART_PORT UART_NUM_0
#define LINK_TX_GPIO -1
#define LINK_RX_GPIO -1

#define CONSOLE_USB_JTAG 1

#define BOARD_HAS_AUDIO 0 /* speaker amplifier on GPIO26, no DAC */
#define BOARD_HAS_RID 0
#define BOARD_HAS_PASSTHRU 0
#define BOARD_HAS_LCD_TEST 0

/* The scanner's own radio is the receiver: no second C5 over a UART. */
#define BOARD_LOCAL_HOST 1

/* Big, rarely read state (the model, lap history, panorama columns and the
 * waterfall) in PSRAM: below the C5's fixed 128 KB RF capture bank there is
 * only ~18 KB of internal static RAM left after the scanner. */
#define BIG_RAM __attribute__((section(".ext_ram.bss")))
