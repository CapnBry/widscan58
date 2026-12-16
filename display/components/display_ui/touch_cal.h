/* On-screen touch calibration (touch_cal.c). Both from the UI task: they
 * show a screen of their own and refresh it themselves, waiting for taps.
 * GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>

/* The console's "touchcal" (debug.c). True when it ran (the UI's screen is
 * then invalidated); false, nothing shown, when the board's touch driver
 * has no calibration. */
bool touch_cal_run(void);
/* Before the UI task's first frame: on a board without usable default
 * ranges (TOUCH_CAL_AT_BOOT) and no stored calibration, calibrate, again
 * until it works. True when it ran. */
bool touch_cal_boot(void);
