/* Gate-crossing detection for one RotorHazard seat. Target independent.
 * GPL-3.0-or-later.
 *
 * Fed one level byte per update (the seat's RSSI or SNR code, 1..254, at
 * the hop rate), it keeps what a RotorHazard node reports: the crossing
 * state, the lap count and time of the last pass, node and pass peak/nadir,
 * and a history of the signal's peaks and nadirs for the server's graph.
 *
 * Behaviour (written for Widscan58 from RotorHazard's documented node
 * protocol, not from its code): a crossing starts when the filtered level
 * reaches enter_at and ends when it drops below exit_at; the pass time is
 * the middle of the crossing's highest plateau: first to last update within
 * `plateau` codes of its peak (lap_set_plateau), across any dips in
 * between, as RotorHazard's nodes do at the peak level itself (plateau 0).
 * At 0.25 dB per code the peak level alone is often a few ms wide, so a
 * tolerance keeps the pass from following whichever update of a broad top
 * reads highest. The filter is a running median over the last
 * LAP_WINDOW_MS (at most LAP_MAX_SAMPLES updates, so above 1000 updates/s
 * the window is shorter), as RotorHazard's nodes use: it removes dropouts
 * and spikes shorter than about half the window, and its output carries the
 * time of the window's middle update. Nothing is reported until the window
 * first spans LAP_WINDOW_MS. The median comes from a histogram of the level
 * codes; update times are kept for every LAP_TS_EVERY-th update and
 * interpolated in between.
 *
 * History: peaks and nadirs of the filtered level, each ended by a reversal
 * of LAP_HYSTERESIS codes, alternating in one queue the server reads one at
 * a time. RotorHazard's marshal page recomputes passes from it (a crossing
 * from above EnterAt to below ExitAt, timed at the middle of its highest
 * level's first to last point), so the history must carry each crossing as
 * this pass rule saw it:
 * - A peak starts with each crossing and ends with it, so every crossing has
 *   its own peaks and the nadir after it is below exit_at, even when the
 *   thresholds are closer than the hysteresis.
 * - Peaks and nadirs of a crossing are held until it ends. Then its first
 *   and last peaks within the plateau tolerance are set to the peak level,
 *   the first starting at the plateau's first update and the last ending at
 *   its last, so the marshal page's rule lands on the pass time. Peaks and
 *   dips inside stay as measured. A crossing longer than LAP_HOLD_MS (e.g.
 *   thresholds below a VTX that sits in range) sends what it holds then and
 *   the rest as measured, with no top set, so the server's graph never
 *   stalls.
 * - A full queue merges away its shallowest wiggle (a peak or nadir with
 *   its lesser neighbour) instead of dropping its oldest entry, so the
 *   highest peaks and lowest nadirs stay; a crossing's top and the nadir
 *   after it are never merged away.
 * - The history starts with a nadir (a peak if the first level is at
 *   enter_at), so the level before the first crossing after a reset is
 *   sent, ended by that crossing.
 * - A quiet level ends no peak or nadir (no reversal of LAP_HYSTERESIS), so
 *   with nothing queued, the peak or nadir in progress is sent as it stands
 *   once it has lasted LAP_OPEN_REPORT_MS, and the next one starts at the
 *   latest level (a level the signal had, not the old extreme): the floor
 *   between passes and after the last one (a nadir, or a peak after a rise
 *   of 1 dB or more), and a crossing past LAP_HOLD_MS. Only a crossing that
 *   holds its entries keeps them back. The server's graph never stalls on a
 *   steady level, and no entry is older than the 16-bit times can carry. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define LAP_HISTORY 16     /* queued peaks and nadirs; merged when full */
#define LAP_HYSTERESIS 4   /* level codes (1 dB) a reversal must exceed to end a peak or nadir */
#define LAP_HOLD_MS 5000   /* longest a crossing holds its peaks and nadirs back from the server */
#define LAP_OPEN_REPORT_MS 1000 /* a peak or nadir in progress is sent after this long when nothing is queued */
#define LAP_WINDOW_MS 255  /* median window */
#define LAP_MAX_SAMPLES 255 /* window cap: one byte per histogram bin */
#define LAP_TS_EVERY 8     /* updates per stored timestamp */
#define LAP_PLATEAU_MAX 31  /* plateau tolerance limit, level codes (7.75 dB) */
#define LAP_PLATEAU_DEFAULT 2 /* 0.5 dB */
/* Enough timestamps for the oldest update's preceding one to survive. */
#define LAP_TS_SLOTS ((LAP_MAX_SAMPLES + 1) / LAP_TS_EVERY + 2)

/* lap_extremum_t flags */
#define LAP_EXT_PEAK 1 /* a peak, else a nadir */
#define LAP_EXT_KEY 2  /* a crossing's top or the nadir after it: never merged away */
#define LAP_EXT_HELD 4 /* in the crossing in progress: not sent until it ends */

typedef struct {
    uint32_t first_ms;     /* first update at this level */
    uint16_t duration_ms;  /* first to last update at this level */
    uint8_t level;
    uint8_t flags;         /* LAP_EXT_* */
} lap_extremum_t;

typedef struct {
    lap_extremum_t e[LAP_HISTORY]; /* oldest first, peaks and nadirs alternating */
    uint8_t n;
} lap_queue_t;

typedef struct {
    /* Settings */
    uint8_t enter_at, exit_at;
    uint8_t plateau;       /* pass plateau tolerance, level codes (0..LAP_PLATEAU_MAX) */
    /* Median window: updates first .. seq - 1 (update k is ring[k & 255]),
     * a histogram of their levels, and the median: the lower middle level,
     * with `below` updates under it. */
    uint8_t ring[256];
    uint8_t bins[256];
    uint32_t ts[LAP_TS_SLOTS]; /* time of update k, for k % LAP_TS_EVERY == 0 */
    uint32_t seq, first;
    uint32_t last_ms;      /* time of update seq - 1 */
    uint8_t med, below;
    bool filled;           /* the window has spanned LAP_WINDOW_MS */
    /* State */
    bool valid;            /* at least one filtered level since the reset */
    uint8_t level;         /* latest filtered level */
    uint32_t level_ms;
    uint8_t node_peak, node_nadir; /* since the reset */
    bool crossing;
    bool hold;             /* the crossing holds its history entries (until it ends or LAP_HOLD_MS) */
    uint32_t cross_ms;     /* the crossing's first update */
    volatile bool entered; /* a crossing started since lap_take_crossing (status LED) */
    uint8_t lap;           /* passes so far (wraps); kept across resets */
    uint32_t pass_ms;      /* time of the last pass */
    uint8_t pass_peak;     /* peak level of the last pass */
    uint8_t pass_nadir;    /* lowest level since the last pass ended */
    uint8_t cur_peak;      /* current crossing's highest level and its plateau */
    uint32_t cur_first_ms, cur_last_ms;
    /* With a plateau tolerance: plat_first[k], the crossing's first update
     * at cur_peak - k or above (k = 0..plateau), and the last update within
     * the tolerance of cur_peak. */
    uint32_t plat_first[LAP_PLATEAU_MAX + 1];
    uint32_t plat_last_ms;
    /* Peak/nadir history: dir is +1 while rising (ext is the highest so
     * far), -1 while falling (ext is the lowest); ext.flags carries
     * LAP_EXT_KEY for the nadir after a crossing. */
    int8_t dir;
    lap_extremum_t ext;
    uint32_t ext_last_ms;
    lap_queue_t hist;
    /* Update interval */
    uint32_t feed_ms;
    uint16_t loop_us;
} lap_seat_t;

/* Power-on state: thresholds as given, plateau LAP_PLATEAU_DEFAULT, lap
 * count 0. */
void lap_init(lap_seat_t *s, uint8_t enter_at, uint8_t exit_at);
/* The pass plateau tolerance in level codes, at most LAP_PLATEAU_MAX; 0
 * times the pass at the peak level only (the plateau code does not run). A
 * crossing in progress restarts its plateau from its peak's first to last
 * update. */
void lap_set_plateau(lap_seat_t *s, unsigned codes);
/* After a frequency change: forget levels, peaks and any crossing; keep
 * the thresholds, the lap count and the last pass (the server tracks laps
 * by the count changing). */
void lap_reset(lap_seat_t *s);
/* One update: level 1..254 at t_ms; loop_us: time since the seat's previous update. */
void lap_feed(lap_seat_t *s, uint32_t t_ms, uint8_t level, uint32_t loop_us);
/* End a crossing in progress now, recording its pass (FORCE_END_CROSSING). */
void lap_end_crossing(lap_seat_t *s);
/* A crossing is in progress or started since the last call, however short it
 * was; clears the latter. From another task than lap_feed's: a crossing that
 * starts during the call counts for this call or the next. */
bool lap_take_crossing(lap_seat_t *s);
/* The oldest peak or nadir ready to send (not held by a crossing in
 * progress), else the one in progress once it has lasted
 * LAP_OPEN_REPORT_MS (unless a crossing holds it); false if none. */
bool lap_pop_extremum(lap_seat_t *s, bool *is_peak, lap_extremum_t *out);
