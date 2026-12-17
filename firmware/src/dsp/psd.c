/* Welch PSD with a rounded 16-bit FFT: esp-sdr's on the S3, fft_r4_sc16.h
 * elsewhere.
 * GPL-3.0-or-later. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "psd.h"
#include "radio.h"

/* Pass 1 per segment: integer sums. Kept for all segments first, so the IQ
 * correction is worked out once per capture (soft float on the C5 cost
 * ~33 us per segment when done per segment). */
typedef struct {
    int32_t si, sq, peak;
} seg_stats_t;
/* Every buffer is in radio_dsp_region() where there is one, else the heap. */
static seg_stats_t *seg_stats; /* PSD_MAX_SEGMENTS */
static int16_t *work;   /* 2 * PSD_MAX_FFT interleaved complex */
static int16_t *window; /* Q15 Hann */
/* Input scaling is block floating point: each segment is shifted left by
 * the most bits that keep it within half the int16 range (one bit of headroom
 * for complex butterfly growth), then its power is scaled back exactly. Real
 * noise only spans a few ADC counts, so a fixed full-scale factor would leave
 * it in the bottom bits of the 16-bit FFT. Powers are expressed relative to a
 * x64 reference (S16_REF_SHIFT), the factor that maps 10-bit full scale onto
 * int16. The FFT halves every stage, so its output is X/N. */
#define S16_REF_SHIFT 6
#define S16_SCALE (1 << S16_REF_SHIFT)
#define S16_MAX_SHIFT 12
/* Integer power accumulator unit: 2^-(2 * (S16_MAX_SHIFT - S16_REF_SHIFT)) of
 * the reference power at shift 0, scaled up by 2^acc_exp. */
#define S16_UNIT_EXP (2 * (S16_MAX_SHIFT - S16_REF_SHIFT))

#if CONFIG_IDF_TARGET_ESP32S3
/* esp-sdr: esp-dsp's aes3 kernel with the sum-branch rounding bias removed,
 * on esp-dsp's sc16 twiddle table. Bit-reversed output. */
#include "dsps_fft2r.h"
extern int s3_fft2r_sc16_rnd(int16_t *data, int N, int16_t *w);
#define FFT_RADIX4 0
#else
/* Elsewhere a rounded radix-4 kernel (fft_r4_sc16.h): same X/N output, about
 * half the instructions of esp-sdr's portable radix-2 one, its own twiddles in
 * flash, digit-reversed input and natural-order output. */
#include "fft_r4_sc16.h"
#define FFT_RADIX4 1
#endif

static uint32_t *acc;    /* power per bin, in units of the result scale */
static uint8_t *valid;
/* Radix-4: input sample -> its position in the work buffer. Radix-2:
 * bit-reversed FFT output index -> fftshifted natural bin. */
static uint16_t *dest;
static unsigned window_n;
static float window_s1, window_s2;

/* Layout in radio_dsp_region(); the region starts 16-byte aligned, as work needs. */
#define REGION_WORK 0
#define REGION_ACC (REGION_WORK + 2 * PSD_MAX_FFT * sizeof(int16_t))
#define REGION_WINDOW (REGION_ACC + PSD_MAX_FFT * sizeof(uint32_t))
#define REGION_DEST (REGION_WINDOW + PSD_MAX_FFT * sizeof(int16_t))
#define REGION_VALID (REGION_DEST + PSD_MAX_FFT * sizeof(uint16_t))
#define REGION_SEG (REGION_VALID + PSD_MAX_FFT)
_Static_assert(REGION_SEG + PSD_MAX_SEGMENTS * sizeof(seg_stats_t) == PSD_REGION_BYTES, "PSD_REGION_BYTES");

esp_err_t psd_init(void) {
    if (acc) return ESP_OK;
    size_t region_bytes;
    uint8_t *region = radio_dsp_region(&region_bytes);
    if (region && region_bytes >= PSD_REGION_BYTES) {
        work = (int16_t *)(region + REGION_WORK);
        acc = (uint32_t *)(region + REGION_ACC);
        window = (int16_t *)(region + REGION_WINDOW);
        dest = (uint16_t *)(region + REGION_DEST);
        valid = region + REGION_VALID;
        seg_stats = (seg_stats_t *)(region + REGION_SEG);
    } else {
        work = heap_caps_aligned_alloc(16, 2 * PSD_MAX_FFT * sizeof(int16_t), MALLOC_CAP_INTERNAL);
        acc = heap_caps_malloc(PSD_MAX_FFT * sizeof(*acc), MALLOC_CAP_INTERNAL);
        window = heap_caps_malloc(PSD_MAX_FFT * sizeof(int16_t), MALLOC_CAP_INTERNAL);
        dest = heap_caps_malloc(PSD_MAX_FFT * sizeof(uint16_t), MALLOC_CAP_INTERNAL);
        valid = heap_caps_malloc(PSD_MAX_FFT, MALLOC_CAP_INTERNAL);
        seg_stats = heap_caps_malloc(PSD_MAX_SEGMENTS * sizeof(seg_stats_t), MALLOC_CAP_INTERNAL);
        if (!(work && acc && window && dest && valid && seg_stats)) {
            acc = NULL; /* psd_compute refuses to run */
            return ESP_ERR_NO_MEM;
        }
    }
#if !FFT_RADIX4
    esp_err_t err = dsps_fft2r_init_sc16(NULL, PSD_MAX_FFT);
    if (err != ESP_OK) return err;
#endif
    return ESP_OK;
}

static void window_setup(unsigned n) {
    if (window_n == n) return;
    window_s1 = window_s2 = 0;
    for (unsigned j = 0; j < n; j++) {
        float w = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * j / n);
        window[j] = (int16_t)lrintf(w * 32767.0f);
        window_s1 += w;
        window_s2 += w * w;
    }
    window_n = n;
#if FFT_RADIX4
    fft_r4_input_pos(dest, n);
#else
    /* The FFT leaves its output in bit-reversed order; instead of a separate
     * reordering pass, power is accumulated straight into the shifted bin. */
    unsigned bits = 0;
    while ((1u << bits) < n) bits++;
    for (unsigned k = 0; k < n; k++) {
        unsigned r = 0;
        for (unsigned b = 0; b < bits; b++) r |= ((k >> b) & 1u) << (bits - 1 - b);
        dest[k] = (uint16_t)((r + n / 2) & (n - 1));
    }
#endif
}

/* Pass 2: remove the mean, IQ correction (Q14 c1, c2: q' = c1 q + c2 i;
 * 1, 0 is exact), Q15 window, optional conjugate, and store at the FFT's
 * input position. Specialised per conj by the caller. */
static inline __attribute__((always_inline)) void window_s16(const uint32_t *seg, unsigned n, int shift,
                                                             int32_t m_i, int32_t m_q, int32_t c1, int32_t c2,
                                                             bool conj) {
    for (unsigned j = 0; j < n; j++) {
        int32_t w = window[j];
        int32_t ci = (radio_word_i(seg[j]) << shift) - m_i;
        int32_t cq = (radio_word_q(seg[j]) << shift) - m_q;
        cq = (cq * c1 + ci * c2 + 8192) >> 14;
        int32_t vi = (ci * w + 16384) >> 15;
        int32_t vq = (cq * w + 16384) >> 15;
        int16_t *at = work + 2 * (FFT_RADIX4 ? dest[j] : j);
        at[0] = (int16_t)vi;
        at[1] = (int16_t)(conj ? -vq : vq);
    }
}

/* Correction from the averaged moments: q' = c1 q + c2 i has q's power equal
 * to i's and no correlation with it. Implausible estimates (no signal at all,
 * or far beyond any real imbalance) leave the samples as they are. */
static void iq_coefficients(const psd_iq_t *iq, float *c1, float *c2) {
    *c1 = 1.0f;
    *c2 = 0.0f;
    if (!iq || !(iq->ii > 0.0f) || !(iq->qq > 0.0f)) return;
    float ratio = sqrtf(iq->qq / iq->ii);     /* Q gain relative to I */
    float rho = iq->iq / sqrtf(iq->ii * iq->qq); /* sin(phase error) */
    if (ratio < 0.7f || ratio > 1.4f || fabsf(rho) > 0.3f) return;
    float s = sqrtf(1.0f - rho * rho);
    *c1 = 1.0f / (ratio * s);
    *c2 = -rho / s;
}
#define IQ_AVG 0.0625f /* per segment: ~4 captures of 4 segments */


/* round(v / 2^bits), half up; bits >= 1. */
static inline int32_t round_shift(int32_t v, unsigned bits) { return (v + (1 << (bits - 1))) >> bits; }

IRAM_ATTR esp_err_t psd_compute(const uint32_t *words, unsigned n, unsigned nfft, unsigned max_segments,
                      float rate_hz, bool conjugate, float usable_hz, unsigned dc_guard,
                      psd_iq_t *iq, psd_result_t *out) {
    if (nfft < 64 || nfft > PSD_MAX_FFT || (nfft & (nfft - 1))) return ESP_ERR_INVALID_ARG;
    if (!acc) return ESP_ERR_INVALID_STATE;
    unsigned segments = n / nfft;
    if (segments > max_segments) segments = max_segments;
    if (segments > PSD_MAX_SEGMENTS) segments = PSD_MAX_SEGMENTS;
    if (!segments) return ESP_ERR_INVALID_SIZE;
    window_setup(nfft);
    memset(acc, 0, nfft * sizeof(*acc));
    const unsigned log2n = 31 - (unsigned)__builtin_clz(nfft);

    /* acc holds integer power in units of 2^acc_exp (see S16_UNIT_EXP).
     * A segment with less input shift (a stronger signal) needs a coarser
     * unit; acc is then rescaled once, so no segment overflows or loses its
     * top bits. One |X/N|^2 is at most 2^29 (|v| < 2^14 per component), so
     * 4 segments fit 32 bits; beyond that, headroom bits are reserved. */
    const unsigned headroom = segments > 4 ? 32 - __builtin_clz(segments - 1) - 2 : 0;
    int acc_exp = -1; /* nothing accumulated yet */

    unsigned saturated = 0;
    int64_t dci = 0, dcq = 0;
    /* Centered moments summed over segments, times nfft: nfft * sum(i^2) -
     * sum(i)^2 per segment (< 2^39 each). */
    int64_t cii = 0, cqq = 0, ciq = 0;
    int64_t t_prep = 0, t_fft = 0, t_power = 0, t = esp_timer_get_time(), t2;
    const unsigned half = nfft / 2;
    /* Pass 1: unpack, sum for the mean, count rail hits, peak. The peak uses
     * one's-complement magnitudes (v ^ sign): both rails, -512 and 511, map to
     * 511, so one compare finds them. The shift bound below has room for
     * the 1 it can under-read. */
    for (unsigned s = 0; s < segments; s++) {
        const uint32_t *seg = words + s * nfft;
        int32_t si = 0, sq = 0, peak = 0;
        if (iq) {
            /* Products of 10-bit values: 2^18 each, so a segment's sums fit 2^29. */
            int32_t pii = 0, pqq = 0, piq = 0;
            for (unsigned j = 0; j < nfft; j++) {
                int32_t i = radio_word_i(seg[j]), q = radio_word_q(seg[j]);
                si += i;
                sq += q;
                pii += i * i;
                pqq += q * q;
                piq += i * q;
                int32_t ai = i ^ (i >> 31), aq = q ^ (q >> 31);
                int32_t m = ai > aq ? ai : aq;
                saturated += m >= 511;
                if (m > peak) peak = m;
            }
            cii += ((int64_t)pii << log2n) - (int64_t)si * si;
            cqq += ((int64_t)pqq << log2n) - (int64_t)sq * sq;
            ciq += ((int64_t)piq << log2n) - (int64_t)si * sq;
        } else {
            for (unsigned j = 0; j < nfft; j++) {
                int32_t i = radio_word_i(seg[j]), q = radio_word_q(seg[j]);
                si += i;
                sq += q;
                int32_t ai = i ^ (i >> 31), aq = q ^ (q >> 31);
                int32_t m = ai > aq ? ai : aq;
                saturated += m >= 511;
                if (m > peak) peak = m;
            }
        }
        seg_stats[s] = (seg_stats_t){.si = si, .sq = sq, .peak = peak};
        dci += si;
        dcq += sq;
    }
    /* IQ correction, once per capture: the moments' average updates the
     * per-LO state with the weight the per-segment updates would have had
     * together, 1 - (1 - IQ_AVG)^segments. */
    float c1 = 1.0f, c2 = 0.0f;
    if (iq) {
        const float k = 1.0f / ((float)segments * (float)nfft * (float)nfft);
        const float ii = (float)cii * k, qq = (float)cqq * k, iqm = (float)ciq * k;
        if (!iq->init) {
            iq->ii = ii;
            iq->qq = qq;
            iq->iq = iqm;
            iq->init = true;
        } else {
            float keep = 1.0f;
            for (unsigned s = 0; s < segments; s++) keep *= 1.0f - IQ_AVG;
            const float a = 1.0f - keep;
            iq->ii += a * (ii - iq->ii);
            iq->qq += a * (qq - iq->qq);
            iq->iq += a * (iqm - iq->iq);
        }
        iq_coefficients(iq, &c1, &c2);
    }
    /* Q14, as window_s16 applies them; the shift bound uses the same
     * values, so it covers the gain the correction really applies. */
    const int32_t k1 = (int32_t)lrintf(c1 * 16384.0f), k2 = (int32_t)lrintf(c2 * 16384.0f);
    const int32_t gain_q14 = abs(k1) + abs(k2) > 16384 ? abs(k1) + abs(k2) : 16384;
    t2 = esp_timer_get_time(); t_prep += t2 - t; t = t2;

    for (unsigned s = 0; s < segments; s++) {
        const uint32_t *seg = words + s * nfft;
        const seg_stats_t *st = &seg_stats[s];
        /* Pass 2: remove the mean (DC/LO leakage), window, optional conjugate.
         * |v - mean| <= peak + |mean|, and the IQ correction can grow Q by
         * up to |c1| + |c2|; keep that below 2^14 after the shift.
         * Windowed values then stay within int16 without clamping. */
        const int32_t ami = (abs(st->si) + (int32_t)nfft - 1) >> log2n, amq = (abs(st->sq) + (int32_t)nfft - 1) >> log2n;
        const int32_t bound = ((st->peak + (ami > amq ? ami : amq)) * gain_q14 + 16383) >> 14;
        int shift = 0;
        while (shift < S16_MAX_SHIFT && (bound << (shift + 1)) <= 16383) shift++;
        int e = 2 * (S16_MAX_SHIFT - shift) + (int)headroom;
        if (e > acc_exp) {
            if (acc_exp >= 0)
                for (unsigned k = 0; k < nfft; k++) acc[k] >>= (unsigned)(e - acc_exp);
            acc_exp = e;
        }
        const unsigned power_shift = (unsigned)(acc_exp - 2 * (S16_MAX_SHIFT - shift));
        /* The mean at the segment's scale, rounded: sum * 2^shift / nfft.
         * No overflow: |mean| <= peak + 1 and peak << shift < 2^14. */
        const int32_t m_i = shift >= (int)log2n ? st->si << (shift - (int)log2n) : round_shift(st->si, log2n - (unsigned)shift);
        const int32_t m_q = shift >= (int)log2n ? st->sq << (shift - (int)log2n) : round_shift(st->sq, log2n - (unsigned)shift);
        if (conjugate) window_s16(seg, nfft, shift, m_i, m_q, k1, k2, true);
        else window_s16(seg, nfft, shift, m_i, m_q, k1, k2, false);
        t2 = esp_timer_get_time(); t_prep += t2 - t; t = t2;
#if FFT_RADIX4
        fft_r4_sc16(work, nfft);
#else
        s3_fft2r_sc16_rnd(work, (int)nfft, dsps_fft_w_table_sc16);
#endif
        t2 = esp_timer_get_time(); t_fft += t2 - t; t = t2;
        for (unsigned k = 0; k < nfft; k++) {
            int32_t re = work[2 * k], im = work[2 * k + 1];
            /* Each square fits int32; the sum can reach 2^31, so add unsigned. */
            acc[FFT_RADIX4 ? (k + half) & (nfft - 1) : dest[k]] += ((uint32_t)(re * re) + (uint32_t)(im * im)) >> power_shift;
        }
        t2 = esp_timer_get_time(); t_power += t2 - t; t = t2;
    }
    /* Full-scale complex tone (amplitude RADIO_FULL_SCALE) -> 1.0 in its bin.
     * The output is X/N of an input scaled by S16_SCALE. */
    const float amp = RADIO_FULL_SCALE * S16_SCALE * window_s1 / nfft;
    const float norm = 1.0f / (segments * amp * amp);
    const float scale = ldexpf(norm, acc_exp - S16_UNIT_EXP);
    const float bin_hz = rate_hz / nfft;
    const unsigned usable_bins = (unsigned)(usable_hz / bin_hz);
    for (unsigned k = 0; k < nfft; k++) {
        unsigned rel = (unsigned)abs((int)k - (int)half);
        valid[k] = rel > dc_guard && rel <= usable_bins;
    }
    out->nfft = nfft;
    out->segments = segments;
    out->bin_hz = bin_hz;
    out->enbw_bins = nfft * window_s2 / (window_s1 * window_s1);
    out->saturated = saturated;
    out->dc_i = (float)dci / (float)(segments * nfft);
    out->dc_q = (float)dcq / (float)(segments * nfft);
    out->prep_us = (uint32_t)t_prep;
    out->fft_us = (uint32_t)t_fft;
    out->power_us = (uint32_t)t_power;
    out->p = acc;
    out->scale = scale;
    out->valid = valid;
    return ESP_OK;
}
