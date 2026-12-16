/* A push button's debounce: a level counts once it has read the same for
 * DEBOUNCE_MS; a press is the change to pressed. Polled (the UI loop), by
 * time, so the poll interval may vary. The first sample is the starting
 * level, so a button already held reports no press until released.
 * No ESP-IDF: host-tested (test/test_button). GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define DEBOUNCE_MS 30

typedef struct {
    bool started;
    bool stable;    /* the debounced level, true = pressed */
    bool raw;       /* the last sample */
    uint32_t since; /* when raw last changed */
} debounce_t;

/* One sample. Returns true once per press. */
bool debounce_poll(debounce_t *d, bool pressed, uint32_t now_ms);
