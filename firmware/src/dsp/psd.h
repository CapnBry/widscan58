/* Welch PSD from a raw snapshot. GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#if RX_TARGET_C5
#define PSD_MAX_FFT 1024 /* the C5 heap is small; c5-race uses 1024 */
#else
#define PSD_MAX_FFT 2048
#endif

/* psd_compute uses at most this many segments (the SEGMENTS limit). */
#define PSD_MAX_SEGMENTS 64

typedef struct {
    unsigned nfft;
    unsigned segments;      /* actually used */
    float bin_hz;
    float enbw_bins;        /* N * sum(w^2) / sum(w)^2 (1.5 for Hann) */
    unsigned saturated;     /* samples at the ADC rails */
    float dc_i, dc_q;       /* mean raw I/Q (LO leakage / DC offset), counts */
    uint32_t *p;            /* nfft bins, natural order; linear power = p[k] * scale */
    float scale;            /* tone-normalised: a full-scale tone's bin -> 1.0 */
    uint8_t *valid;         /* bins usable for metrics */
    uint32_t prep_us, fft_us, power_us; /* time breakdown */
} psd_result_t;

/* Where radio_dsp_region() exists, psd keeps all its buffers in its first
 * PSD_REGION_BYTES (psd.c, REGION_*); the rest is free for others. */
#define PSD_REGION_BYTES (13 * PSD_MAX_FFT + 12 * PSD_MAX_SEGMENTS)

/* Digital IQ imbalance correction, one state per LO. The I/Q gain ratio and
 * correlation are averaged over segments (each segment's mean removed), the
 * state updated once per capture, and Q is rebuilt orthogonal to I with I's
 * power before the FFT. Valid for proper
 * (circular) signals, which noise, FM video and pairs of independent signals
 * all are. The PHY's own IQ calibration leaves ~20-40 dB of image rejection;
 * this gave 55-58 dB on the C5 (docs/claude-log.md, image rejection). */
typedef struct {
    float ii, qq, iq; /* averaged centered moments, counts^2 */
    bool init;
} psd_iq_t;

esp_err_t psd_init(void);
/* words: packed I/Q (radio.h). Uses floor(n/nfft) non-overlapping Hann
 * segments (at most max_segments and PSD_MAX_SEGMENTS). Each segment has its
 * mean removed.
 * Bins within +/-dc_guard of the LO and beyond +/-usable_hz are marked invalid.
 * iq: IQ correction state for this LO, updated and applied; NULL = off. */
esp_err_t psd_compute(const uint32_t *words, unsigned n, unsigned nfft, unsigned max_segments,
                      float rate_hz, bool conjugate, float usable_hz, unsigned dc_guard,
                      psd_iq_t *iq, psd_result_t *out);
