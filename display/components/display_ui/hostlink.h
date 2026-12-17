/* The display's link to its widscan58: frames, replies and RotorHazard
 * bytes in, command lines and RotorHazard requests out. Where the
 * widscan58 is (a UART, the simulator, the scanner in this image) is the
 * backend's business, one per image: hostlink_backend.h.
 * GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HOSTLINK_BAUD 921600

void hostlink_init(void);
/* Last in app_main: what the backend runs once the display is up (the
 * local scanner's scan task, which rarely yields). */
void hostlink_start(void);
/* One command line; the newline is added. */
void hostlink_send(const char *line);
void hostlink_send_bytes(const uint8_t *p, size_t n);
/* The UI loop's wait for its next pass: one every loop_ms, or with sync as
 * the backend paces it (the local scanner: after its rotations, at most one
 * per loop_ms). True: a full pass; false: only the input (input: wanted
 * between synced passes, e.g. while a press is in progress; the local
 * scanner gives one every 2nd hop). */
bool hostlink_ui_next(uint32_t loop_ms, bool sync, bool input);
/* Where the widscan58 is, for the "searching" text. */
const char *hostlink_where(void);
/* Passthrough flashing (passthru.c): whether this build has it (the
 * board, BOARD_HAS_PASSTHRU, and the UART backend), and running it after
 * passthru_requested() (does not return). */
bool hostlink_has_passthru(void);
void hostlink_passthru_run(void);

/* Raw mode (lap timer mode: RotorHazard's protocol has no framing): input
 * goes to a byte stream for hostlink_raw_read instead of the frame parser. */
void hostlink_set_raw(bool on);
bool hostlink_is_raw(void);
void hostlink_raw_flush(void);
/* Up to n bytes within timeout_ms; returns how many. */
size_t hostlink_raw_read(uint8_t *p, size_t n, int timeout_ms);
/* Input from the backend, raw or to the parser. */
void hostlink_rx(const uint8_t *p, size_t n);
