/* The board's push button (BUTTON_GPIO, low = pressed): each press toggles
 * the backlight between its setting and 1 % (lcd_dim; not saved, so a
 * restart is back at the setting). Boards without BUTTON_GPIO: no-ops.
 * GPL-3.0-or-later. */
#pragma once

void button_init(void);
/* From the UI loop: reads and debounces the pin. */
void button_poll(void);
