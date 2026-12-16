/* The display's link to its widscan58: the UART, the simulator (WS_SIM) or
 * the scanner in this image (WS_LOCAL_HOST, local_host.c). GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "board.h" /* HOSTLINK_UART, HOSTLINK_TX_GPIO, HOSTLINK_RX_GPIO */

#define HOSTLINK_BAUD 921600

void hostlink_init(void);
/* One command line; the newline is added. */
void hostlink_send(const char *line);

/* Raw mode (lap timer mode: RotorHazard's protocol has no framing): input
 * goes to a byte stream for hostlink_raw_read instead of the frame parser. */
void hostlink_set_raw(bool on);
bool hostlink_is_raw(void);
void hostlink_raw_flush(void);
/* Up to n bytes within timeout_ms; returns how many. */
size_t hostlink_raw_read(uint8_t *p, size_t n, int timeout_ms);
void hostlink_send_bytes(const uint8_t *p, size_t n);
/* Input from the port (or the simulator), raw or to the parser. */
void hostlink_rx(const uint8_t *p, size_t n);

/* Simulator (WS_SIM): answers hostlink_send and streams frames into the parser. */
void sim_start(void);
void sim_command(const char *line);
void sim_bytes(const uint8_t *p, size_t n); /* RotorHazard commands */
