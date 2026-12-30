/* The touch panel: one driver per controller (touch_<name>.c, built by the
 * board's TOUCH_DRIVER_<name>; touch.c picks it). GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>

void touch_init(void);
typedef enum {
    TOUCH_NONE, /* not pressed */
    TOUCH_BAD,  /* pressed, but the readings disagree (light pressure, a finger lifting) */
    TOUCH_OK,   /* pressed, the point in the board's landscape (lvport.c turns it, lvport_rotate) */
} touch_t;

touch_t touch_read(int *x, int *y);

typedef struct {
    void (*init)(void);
    touch_t (*read)(int *x, int *y);
} touch_driver_t;
extern const touch_driver_t touch_xpt2046, touch_cst816d, touch_st7123;
