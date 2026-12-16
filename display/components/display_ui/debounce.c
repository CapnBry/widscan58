/* Push button debounce (debounce.h). GPL-3.0-or-later. */
#include "debounce.h"

bool debounce_poll(debounce_t *d, bool pressed, uint32_t now_ms) {
    if (!d->started) {
        d->started = true;
        d->stable = d->raw = pressed;
        d->since = now_ms;
        return false;
    }
    if (pressed != d->raw) {
        d->raw = pressed;
        d->since = now_ms;
        return false;
    }
    if (d->raw == d->stable || now_ms - d->since < DEBOUNCE_MS) return false;
    d->stable = d->raw;
    return d->stable;
}
