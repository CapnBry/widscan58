/* GPL-3.0-or-later. */
#include <string.h>
#include "lap.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#else
#define IRAM_ATTR /* host builds (test/) */
#endif

static uint16_t span_ms(uint32_t from, uint32_t to) {
    uint32_t d = to - from;
    return d > 65535 ? 65535 : (uint16_t)d;
}

/* ---- History queue (see lap.h) ---- */

static void queue_remove(lap_queue_t *q, unsigned i, unsigned k) {
    for (unsigned j = i; j + k < q->n; j++) q->e[j] = q->e[j + k];
    q->n = (uint8_t)(q->n - k);
}

/* A full queue: merge away its shallowest wiggle. A middle entry goes with
 * the lesser of its neighbours (around a nadir the lower peak, around a peak
 * the higher nadir; on a tie the later one, its span merged into the
 * earlier), so the alternation and the highest peaks and lowest nadirs stay.
 * Never a key entry, nor a held peak within the plateau of the crossing in
 * progress (it may become its top; a lesser neighbour within it leaves a
 * higher one that is too). With nothing to merge, the oldest entry goes.
 * Rare: kept out of IRAM. */
static __attribute__((noinline)) void queue_make_room(lap_seat_t *s) {
    lap_queue_t *q = &s->hist;
    unsigned best = 0, best_depth = 256;
    bool best_later = false;
    for (unsigned i = 1; i + 1 < q->n; i++) {
        const lap_extremum_t *a = &q->e[i - 1], *m = &q->e[i], *b = &q->e[i + 1];
        bool peak = m->flags & LAP_EXT_PEAK;
        if (m->flags & LAP_EXT_KEY) continue;
        if (peak && (m->flags & LAP_EXT_HELD) && m->level + s->plateau >= s->cur_peak) continue;
        bool later = peak ? b->level >= a->level : b->level <= a->level;
        const lap_extremum_t *x = later ? b : a;
        if (x->flags & LAP_EXT_KEY) continue;
        unsigned depth = m->level > x->level ? m->level - x->level : x->level - m->level;
        if (depth < best_depth) {
            best_depth = depth;
            best = i;
            best_later = later;
        }
    }
    if (!best) {
        queue_remove(q, 0, 1);
    } else if (best_later) {
        lap_extremum_t *a = &q->e[best - 1];
        const lap_extremum_t *b = &q->e[best + 1];
        if (a->level == b->level) a->duration_ms = span_ms(a->first_ms, b->first_ms + b->duration_ms);
        queue_remove(q, best, 2);
    } else {
        queue_remove(q, best - 1, 2);
    }
}

static IRAM_ATTR void ext_start(lap_seat_t *s, uint8_t v, uint32_t t, uint8_t flags) {
    s->ext = (lap_extremum_t){.first_ms = t, .level = v, .flags = flags};
    s->ext_last_ms = t;
}

/* Queue the peak or nadir in progress (held while in a crossing). */
static IRAM_ATTR void ext_close(lap_seat_t *s) {
    lap_extremum_t e = s->ext;
    e.duration_ms = span_ms(e.first_ms, s->ext_last_ms);
    e.flags = (uint8_t)((e.flags & LAP_EXT_KEY) | (s->dir > 0 ? LAP_EXT_PEAK : 0) | (s->hold ? LAP_EXT_HELD : 0));
    if (s->hist.n == LAP_HISTORY) queue_make_room(s);
    s->hist.e[s->hist.n++] = e;
}

/* A crossing has held its entries for LAP_HOLD_MS: send them and the rest
 * of it as measured, without the top set at its end. Once per long
 * crossing: kept out of IRAM. */
static __attribute__((noinline)) void history_hold_expired(lap_seat_t *s) {
    for (unsigned i = 0; i < s->hist.n; i++) s->hist.e[i].flags &= (uint8_t)~LAP_EXT_HELD;
    s->hold = false;
}

/* The crossing ends (still s->crossing): end its last peak, start the nadir
 * after it (a key entry), and, if it still holds its entries, release them
 * and set its top: the first and last held peaks within the plateau become
 * the peak level, from the plateau's first update to its last. Once per
 * crossing: kept out of IRAM. */
static __attribute__((noinline)) void history_end_crossing(lap_seat_t *s, uint32_t first, uint32_t last) {
    if (s->dir > 0) {
        ext_close(s);
        s->dir = -1;
        ext_start(s, s->level, s->level_ms, LAP_EXT_KEY);
    } else {
        s->ext.flags |= LAP_EXT_KEY;
    }
    if (!s->hold) return; /* held past LAP_HOLD_MS: sent as measured */
    s->hold = false;
    lap_queue_t *q = &s->hist;
    int top_first = -1, top_last = -1;
    for (unsigned i = 0; i < q->n; i++) {
        lap_extremum_t *e = &q->e[i];
        if (!(e->flags & LAP_EXT_HELD)) continue;
        e->flags &= (uint8_t)~LAP_EXT_HELD;
        if ((e->flags & LAP_EXT_PEAK) && e->level + s->plateau >= s->cur_peak) {
            if (top_first < 0) top_first = (int)i;
            top_last = (int)i;
        }
    }
    if (top_first < 0) return; /* only if the queue held nothing but key entries */
    lap_extremum_t *f = &q->e[top_first], *l = &q->e[top_last];
    f->duration_ms = span_ms(first, f->first_ms + f->duration_ms);
    f->first_ms = first;
    l->duration_ms = span_ms(l->first_ms, last);
    f->level = l->level = s->cur_peak;
    f->flags |= LAP_EXT_KEY;
    l->flags |= LAP_EXT_KEY;
}

/* ---- Seat ---- */

void lap_init(lap_seat_t *s, uint8_t enter_at, uint8_t exit_at) {
    memset(s, 0, sizeof(*s));
    s->enter_at = enter_at;
    s->exit_at = exit_at;
    s->plateau = LAP_PLATEAU_DEFAULT;
    lap_reset(s);
}

void lap_set_plateau(lap_seat_t *s, unsigned codes) {
    if (codes > LAP_PLATEAU_MAX) codes = LAP_PLATEAU_MAX;
    if (s->plateau == codes) return;
    s->plateau = (uint8_t)codes;
    for (unsigned k = 0; k <= codes; k++) s->plat_first[k] = s->cur_first_ms;
    s->plat_last_ms = s->cur_last_ms;
}

void lap_reset(lap_seat_t *s) {
    memset(s->bins, 0, sizeof(s->bins));
    s->seq = s->first = 0;
    s->med = s->below = 0;
    s->filled = false;
    s->valid = false;
    s->level = 0;
    s->node_peak = 0;
    s->node_nadir = 255;
    s->crossing = false;
    s->hold = false;
    s->entered = false;
    s->pass_nadir = 255;
    s->dir = +1;
    s->ext.level = 0;
    s->ext.flags = 0;
    s->hist.n = 0;
    s->feed_ms = 0;
    s->loop_us = 0;
}

static void end_crossing(lap_seat_t *s) {
    uint32_t first = s->cur_first_ms, last = s->cur_last_ms;
    if (s->plateau) {
        first = s->plat_first[s->plateau];
        last = s->plat_last_ms;
    }
    history_end_crossing(s, first, last);
    s->crossing = false;
    s->lap++;
    s->pass_ms = first + (last - first) / 2;
    s->pass_peak = s->cur_peak;
    s->pass_nadir = s->level;
}

static IRAM_ATTR void filtered(lap_seat_t *s, uint32_t t, uint8_t v) {
    s->level = v;
    s->level_ms = t;
    if (v > s->node_peak) s->node_peak = v;
    if (v < s->node_nadir) s->node_nadir = v;

    /* Peaks and nadirs, with hysteresis so noise does not flood the queue. */
    if (!s->valid) {
        s->dir = v >= s->enter_at ? +1 : -1; /* the level before the first crossing is a nadir */
        ext_start(s, v, t, 0);
    } else if (v == s->ext.level) {
        s->ext_last_ms = t;
    } else if (s->dir > 0 ? v > s->ext.level : v < s->ext.level) {
        ext_start(s, v, t, s->ext.flags & LAP_EXT_KEY);
    } else if (s->dir > 0 ? v + LAP_HYSTERESIS <= s->ext.level : v >= s->ext.level + LAP_HYSTERESIS) {
        ext_close(s);
        s->dir = (int8_t)-s->dir;
        ext_start(s, v, t, 0);
    }
    s->valid = true;

    /* Crossing and pass. */
    unsigned n = s->plateau;
    if (!s->crossing && v >= s->enter_at) {
        /* The nadir before it ends here, and its first peak starts here, as its plateau does. */
        if (s->dir < 0) ext_close(s);
        s->dir = +1;
        ext_start(s, v, t, 0);
        s->crossing = true;
        s->hold = true;
        s->cross_ms = t;
        s->entered = true;
        s->cur_peak = v;
        s->cur_first_ms = s->cur_last_ms = t;
        if (n) {
            for (unsigned k = 0; k <= n; k++) s->plat_first[k] = t;
            s->plat_last_ms = t;
        }
    } else if (s->crossing) {
        if (s->hold && t - s->cross_ms >= LAP_HOLD_MS) history_hold_expired(s);
        if (v > s->cur_peak) {
            if (n) { /* the levels above the old peak are first reached now */
                unsigned d = v - s->cur_peak;
                for (unsigned k = n + 1; k-- > 0;) s->plat_first[k] = k >= d ? s->plat_first[k - d] : t;
            }
            s->cur_peak = v;
            s->cur_first_ms = s->cur_last_ms = t;
        } else if (v == s->cur_peak) {
            s->cur_last_ms = t;
        }
        if (n && v + n >= s->cur_peak) s->plat_last_ms = t;
        if (v < s->exit_at) end_crossing(s);
    }
    if (!s->crossing && v < s->pass_nadir) s->pass_nadir = v;
}

/* Time of update k in the window: stored for every LAP_TS_EVERY-th update,
 * interpolated in between (towards the next stored one, or the newest). */
static IRAM_ATTR uint32_t time_of(const lap_seat_t *s, uint32_t k) {
    uint32_t k0 = k - k % LAP_TS_EVERY, k1 = k0 + LAP_TS_EVERY;
    uint32_t t0 = s->ts[(k0 / LAP_TS_EVERY) % LAP_TS_SLOTS], t1;
    if (k == k0) return t0;
    if (k1 < s->seq) {
        t1 = s->ts[(k1 / LAP_TS_EVERY) % LAP_TS_SLOTS];
    } else {
        k1 = s->seq - 1;
        t1 = s->last_ms;
    }
    return t0 + (uint32_t)((uint64_t)(t1 - t0) * (k - k0) / (k1 - k0));
}

/* Move the median to the lower middle level of the n updates in the window. */
static void median_settle(lap_seat_t *s) {
    uint32_t n = s->seq - s->first;
    if (!n) return;
    unsigned r = (n - 1) / 2, below = s->below, med = s->med;
    while (below > r) below -= s->bins[--med];
    while (below + s->bins[med] <= r) below += s->bins[med++];
    s->below = (uint8_t)below;
    s->med = (uint8_t)med;
}

static void drop_oldest(lap_seat_t *s) {
    uint8_t v = s->ring[s->first & 255];
    s->bins[v]--;
    if (v < s->med) s->below--;
    s->first++;
}

IRAM_ATTR void lap_feed(lap_seat_t *s, uint32_t t_ms, uint8_t level, uint32_t loop_us) {
    s->loop_us = loop_us > 65535 ? 65535 : (uint16_t)loop_us;
    s->feed_ms = t_ms;
    if (s->seq - s->first == LAP_MAX_SAMPLES) { /* full: the window is shorter than LAP_WINDOW_MS */
        drop_oldest(s);
        s->filled = true;
    }
    uint32_t k = s->seq++;
    if (k % LAP_TS_EVERY == 0) s->ts[(k / LAP_TS_EVERY) % LAP_TS_SLOTS] = t_ms;
    s->last_ms = t_ms;
    s->ring[k & 255] = level;
    s->bins[level]++;
    if (level < s->med) s->below++;
    while (s->seq - s->first > 1 && t_ms - time_of(s, s->first) >= LAP_WINDOW_MS) {
        drop_oldest(s);
        s->filled = true;
    }
    median_settle(s);
    if (!s->filled) return;
    filtered(s, time_of(s, s->first + (s->seq - s->first - 1) / 2), s->med);
}

void lap_end_crossing(lap_seat_t *s) {
    if (s->crossing) end_crossing(s);
}

bool lap_take_crossing(lap_seat_t *s) {
    bool entered = s->entered;
    if (entered) s->entered = false;
    return entered || s->crossing;
}

/* Nothing queued: send the peak or nadir in progress as it stands once it
 * has lasted LAP_OPEN_REPORT_MS, unless a crossing holds it, and start the
 * next one at the latest level (the extreme since then), so every entry
 * carries a level the signal had. */
static bool pop_open(lap_seat_t *s, bool *is_peak, lap_extremum_t *out) {
    if (!s->valid || s->hold || s->level_ms - s->ext.first_ms < LAP_OPEN_REPORT_MS) return false;
    *is_peak = s->dir > 0;
    *out = s->ext;
    out->duration_ms = span_ms(s->ext.first_ms, s->ext_last_ms);
    out->flags = (uint8_t)((s->ext.flags & LAP_EXT_KEY) | (*is_peak ? LAP_EXT_PEAK : 0));
    ext_start(s, s->level, s->level_ms, s->ext.flags & LAP_EXT_KEY);
    return true;
}

bool lap_pop_extremum(lap_seat_t *s, bool *is_peak, lap_extremum_t *out) {
    lap_queue_t *q = &s->hist;
    if (!q->n) return pop_open(s, is_peak, out);
    if (q->e[0].flags & LAP_EXT_HELD) return false;
    *out = q->e[0];
    *is_peak = (out->flags & LAP_EXT_PEAK) != 0;
    queue_remove(q, 0, 1);
    return true;
}
