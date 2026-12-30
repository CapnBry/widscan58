/* The C5 boards' hardware configuration: one image for all of them, and
 * the board's pins and drivers in the "board" partition, flashed with it
 * (boards/<name>.json, packed by tools/board_image.py, which has the same
 * layout). board_c5.h maps the BOARD_* defines to it. GPL-3.0-or-later. */
#pragma once
#include <stdint.h>

#define HW_MAGIC 0x31485357u /* "WSH1"; change it with the layout */

enum { HW_TOUCH_XPT2046 = 1, HW_TOUCH_CST816D = 2 };

/* Pins: -1 for none. */
typedef struct {
    uint32_t magic;
    uint32_t crc; /* CRC-32 of the rest */
    char name[32];
    uint32_t lcd_pclk_hz;
    int8_t lcd_sclk, lcd_mosi, lcd_miso, lcd_cs, lcd_dc;
    int8_t backlight, button;
    uint8_t lcd_rot270; /* landscape: 0: turned 90 degrees, 1: 270 */
    uint8_t lcd_bgr, lcd_invert;
    uint8_t touch; /* HW_TOUCH_* */
    int8_t touch_cs;              /* XPT2046, on the panel's SPI bus */
    int8_t touch_sda, touch_scl;  /* CST816D */
    int8_t audio;                 /* PDM output to the speaker amplifier */
    uint8_t touch_addr;           /* CST816D */
    uint8_t touch_cal_at_boot;    /* XPT2046: calibrate while none is stored */
    uint8_t reserved[3];
} hw_t;
_Static_assert(sizeof(hw_t) == 64, "tools/board_image.py has this layout");

extern hw_t g_hw;
/* Reads g_hw; without a valid configuration it logs that and does not
 * return: no pin is safe to drive. */
void hw_load(void);
