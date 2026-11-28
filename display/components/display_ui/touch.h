/* The touch panel: one driver per controller (touch_<name>.c, picked by
 * the board's TOUCH_DRIVER_<name>). GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>

void touch_init(void);
typedef enum {
    TOUCH_NONE, /* not pressed */
    TOUCH_BAD,  /* pressed, but the readings disagree (light pressure, a finger lifting) */
    TOUCH_OK,   /* pressed, the point in screen coordinates (landscape) */
} touch_t;

touch_t touch_read(int *x, int *y);
/* The raw panel reading, for touch_cal.c. False if not pressed. */
bool touch_read_raw(int *px, int *py);
/* Set and store the raw-to-screen affine (6 floats). */
void touch_set_calibration(const float c[6]);
