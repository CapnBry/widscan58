/* WS_LOCAL_HOST: the scanner in this image as the display's host. GPL-3.0+ */
#pragma once

/* Creates the local link and boots the scanner; from hostlink_init(), after
 * the display's own memory is allocated. */
void local_host_init(void);
/* Starts the scan task. Last in app_main. */
void local_host_start_scan(void);
/* A command line, newline added; or raw RotorHazard bytes. */
void local_host_send(const char *line);
void local_host_send_bytes(const uint8_t *p, size_t n);
