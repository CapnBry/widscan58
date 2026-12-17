/* The board this build is for: its panel, touch controller, pins and
 * features. One header per board (board_*.h), picked by a BOARD_* define
 * from platformio.ini. A board header defines:
 *
 *   BOARD_NAME                   shown on the console at boot
 *   LCD_W, LCD_H                 the screen in landscape, px
 *   LCD_DRIVER_<name>            which lcd_<name>.c drives the panel
 *   LCD_ALIGN                    draw windows rounded out to this many px
 *                                (1: none; a power of 2)
 *   LCD_PCLK_HZ                  panel clock after setup (-D overrides)
 *   LCD_ROTATION                 (drivers that turn in software) 90 or 270
 *   LCD_PIN_*                    the driver's pins
 *   LCD_PANEL_BGR, LCD_PANEL_INVERT  (ST7789, optional, default 0 and 1)
 *   BL_GPIO, BL_PWM_HZ           backlight (LEDC PWM, high = on)
 *   BUTTON_GPIO                  (optional) push button, low = pressed:
 *                                toggles the backlight to 1 % (button.c)
 *   TOUCH_DRIVER_<name>          which touch_<name>.c reads the touch panel
 *   TOUCH_PIN_*                  its pins
 *   TOUCH_CAL_AT_BOOT            (optional, default 0) 1: the touch's fixed
 *                                ranges don't fit this board: calibrate at
 *                                boot while none is stored (touch_cal.c)
 *   LV_BUF_ROWS, LV_BUF_ROWS_LOW LVGL draw buffer rows (two buffers, full
 *                                width); LOW while the RemoteID radios run
 *   HOSTLINK_UART, HOSTLINK_TX_GPIO, HOSTLINK_RX_GPIO  the UART to the widscan58
 *                                (only boards built with WS_HOSTLINK=uart;
 *                                hostlink_backend.h)
 *   CONSOLE_USB_JTAG             1: the debug console (debug.c) is the
 *                                chip's USB Serial/JTAG, 0: UART0
 *   CONSOLE_TASK_PRIO            (optional, default 3) the console task's
 *                                FreeRTOS priority
 *   BOARD_HAS_AUDIO, BOARD_HAS_RID, BOARD_HAS_PASSTHRU
 *                                lap callouts (audio.c), the RemoteID
 *                                receiver (rid_radio.c), flashing the
 *                                widscan58 through the display
 *                                (passthru.c)
 *   AUDIO_GPIO                   (chips without a DAC) the callouts' PDM
 *                                output, into the speaker amplifier
 *   AUDIO_TASK_PRIO              (optional, default 3) the callouts' task
 *                                priority
 * GPL-3.0-or-later. */
#pragma once

#if defined(BOARD_CYD)
#include "board_cyd.h"
#elif defined(BOARD_CYDS3)
#include "board_cyds3.h"
#elif defined(BOARD_NICEC5)
#include "board_nicec5.h"
#elif defined(BOARD_NMCYDC5)
#include "board_nmcydc5.h"
#else
#error "no board: build with -DBOARD_CYD, -DBOARD_CYDS3, -DBOARD_NICEC5 or -DBOARD_NMCYDC5 (platformio.ini)"
#endif

#ifndef CONSOLE_TASK_PRIO
#define CONSOLE_TASK_PRIO 3
#endif

#ifndef AUDIO_TASK_PRIO
#define AUDIO_TASK_PRIO 3
#endif

#ifndef TOUCH_CAL_AT_BOOT
#define TOUCH_CAL_AT_BOOT 0
#endif

#if (LCD_ALIGN & (LCD_ALIGN - 1)) || LCD_W % LCD_ALIGN || LCD_H % LCD_ALIGN
#error "LCD_ALIGN must be a power of 2 that divides LCD_W and LCD_H"
#endif
