/* What the XPT2046 driver (touch_xpt2046.c) has beyond touch.h: the raw
 * readings and the stored calibration, for touch_cal.c. GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>

/* The raw panel reading. False if not pressed. */
bool touch_read_raw(int *px, int *py);
/* Whether a calibration is stored (else the board's fixed ranges). */
bool touch_has_calibration(void);
/* Set and store the raw-to-screen affine (6 floats). */
void touch_set_calibration(const float c[6]);
