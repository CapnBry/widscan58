/* The host link over USB Serial/JTAG and the host UART, whichever last
 * sent something (link.h). GPL-3.0-or-later. */
#pragma once

/* Installs both drivers and starts the link (link_start). */
void link_serial_init(void);
