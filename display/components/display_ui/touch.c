/* The board's touch driver (touch.h). GPL-3.0-or-later. */
#include "touch.h"

#include "board.h"

static const touch_driver_t *driver(void) {
#if BOARD_C5
    return TOUCH_IS_XPT2046 ? &touch_xpt2046 : &touch_cst816d;
#elif TOUCH_DRIVER_XPT2046
    return &touch_xpt2046;
#elif TOUCH_DRIVER_ST7123
    return &touch_st7123;
#else
#error "no TOUCH_DRIVER_<name> in the board header"
#endif
}

void touch_init(void) { driver()->init(); }
touch_t touch_read(int *x, int *y) { return driver()->read(x, y); }
