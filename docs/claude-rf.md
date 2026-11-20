# RF characteristics

How the ESP32 radios behave as receivers in this project: sample paths,
filters, bands, spurs, gain and calibration. Overview in
[../CLAUDE.md](../CLAUDE.md); measurements and history in [claude-log.md](claude-log.md).

## The esp-sdr capture path

What esp-sdr (reference commit `06a5ca4`) showed about each chip. esp-sdr pins
ESP-IDF `25fe69f9…` (6.2.0-dev); we build on 5.5.5, whose PHY functions
`tools/check_phy_abi.sh` shows identical.

| Item | ESP32-C5 | ESP32-S3 |
|---|---|---|
| esp-sdr source | `families/c5_c6_c61/receiver.c`, `targets/esp32c5/*` | `targets/esp32s3/receiver.c` (snapshot `capture()`), `common/ring_capture.c` (continuous ring) |
| Capture trigger | `adctrig(n-1,0,0,divider*2,…)` from the PHY cert-test library | Register writes: control `0x60033d5c` (bit 19 trigger, bit 18 done), pack config `0x60033d90`, SRAM owner `0x600c101c` |
| Buffer | `0x40830000`, in the reserved 128 KiB bank `0x40820000–0x40840000` (the "RF dump bank") | `0x3fcd0000`; linker guards keep data/bss below `0x3fcb0000` |
| Max snapshot | 16380 complex samples | 16380 complex samples |
| Sample word | I bits 0–9, Q bits 10–19 (signed 10-bit), gain metadata in bits 20+ | same |
| Sample rates | 80/40/20/10/8/4 MS/s | 80 / 40 (bit 15) / 16 (bit 16) MS/s |
| Analog filter | BBTOP `0x67` regs 6/7. Mode 0: 11–23 MHz; mode 1: 24–48 MHz or open | BBTOP `0x67` host 0 regs 4/5, 13–69 MHz (code 60 ≈ 13 MHz, code 0 ≈ 69 MHz) |
| Tuning | `rx_recalibrate()` + `phy_set_chanfreq(mhz, mode)`; whole MHz | `rx_recalibrate()` + `set_chanfreq(2412,0)` + `set_rf_freq_offset(0, mhz, offset_khz)`; kHz steps |
| Gain | `force_rx_gain(manual, idx, 0)`; indices are not dB | same; max index ≤ 82 |
| FFT | portable Q15 (ours: radix-4 S16R) | SIMD `s3_fft_rnd.S` |

Every frame carries the gain index used. Gain stays manual while scanning:
AGC would hide RSSI changes. The spectrum is conjugated on the S3 (RF above
the LO shows at negative baseband): `psd.c` conjugates before the FFT, and `RAWIQ` frames say whether the samples are conjugated.

## Band profiles

**Design rule:** everything band-specific (channel centers, window widths, LO
grouping span, filter, sample rate, display span) lives in a band profile
(`profile.c`) that the device sends to the UI (`PROFILE?`). The DSP and the
web UI work only in Hz from that profile, so the S3 and C5 run the same
scanner, metrics, protocol and UI code; only the radio backend and the
profile differ.

### `c5-race` (real)

Raceband R1–R8: 5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917 MHz, 37 MHz
apart. Analog FM video occupies about 15–20 MHz of RF (Carson's rule; 6.5 MHz
is the audio subcarrier offset, not the RF width), most of the energy within
±4–6 MHz of the carrier.

| Parameter | Value |
|---|---|
| Sample rate | 80 MS/s |
| Analog filter | PHY mode 1, code 0 (≈ 48 MHz full width) |
| Usable span per capture | ±24 MHz passband inside ±40 MHz Nyquist |
| RSSI window | ±5 MHz |
| Search window (peak, center, OBW) | ±12 MHz |
| Group span / single-mode LO offset | 40 MHz / −8 MHz |
| Pair LOs (Raceband) | 5677 / 5751 / 5825 / 5899 MHz (half-MHz midpoints rounded up; channels at −19 / +18 MHz) |
| FFT | 4 × 1024-point Welch from 4096 samples, 78.1 kHz bins |

R8 is above esp-sdr's validated 5150–5895 MHz; LOs up to 5958 MHz tune and
capture normally.

### `s3-race24` (scaled mock-up)

Raceband's 8 slots of 37 MHz (5639.5–5935.5 MHz, 296 MHz with half a spacing
of margin at each end) are scaled linearly onto 2400.0–2483.5 MHz:
k = 83.5 / 296 = 0.28209, spacing 10.4375 MHz, channel *i* (0…7) at
2400 + 5.21875 × (2*i* + 1) MHz (R1 2405.219 … R8 2478.281). The channels stay
equally spaced, so IMD3 relationships carry over exactly (2·R2 − R3 = R1).

Every bandwidth-like parameter is scaled by k, so a capture sees the same
share of the band, in channels, as on the C5:

| Parameter | C5 | S3 |
|---|---|---|
| Analog filter | 48 MHz | code 60, ≈ 13 MHz (the S3's narrowest; flat to ±6.5 MHz, −10 dB at ±8) |
| Usable span | ±40 MHz | ±11.3 MHz, captured at 40 MS/s; bins outside are discarded |
| Passband | ±24 MHz | ±6.77 MHz |
| RSSI / search window | ±5 / ±12 MHz | ±1.41 / ±3.39 MHz |
| Group span / single offset | 40 / −8 MHz | 11.29 / −2.26 MHz |
| FFT | 4 × 1024 at 80 MS/s | 4 × 1024 at 40 MS/s (39 kHz bins; 2048 points halve the hop rate) |

Where the mock differs from the C5: a neighbour outside the C5's Nyquist
folds back into its capture, while the S3's scaled neighbour (≈ ±15.7 MHz) is
inside the real Nyquist band and only leaks through the filter skirt; the
filter skirts differ; and the 2.4 GHz band is full of Wi-Fi, BLE and ELRS
traffic, so a clean empty-channel baseline is hard to get. Real 2.4 GHz VTXs
are not scaled (~18 MHz wide). Use the S3 for pipeline, protocol and UI work,
not for RF character.

## Receive path

The raw I/Q debug path found by esp-sdr gives complex samples from the ADC.
Each hop tunes an LO, waits for it to settle (`SETTLE`,
100 µs, overlapped with the previous hop's DSP), captures N samples, and runs
a Welch-averaged FFT (default 4 × 1024 points). Channels within 40 MHz share
one LO in `MODE GROUP` (bands A, B and F take 3 LOs; R, E and L take 4),
placed clear of every channel center where it can (`planner.c`). `MODE SINGLE`
gives each channel its own LO.

| | ESP32-C5 | ESP32-S3 |
|---|---|---|
| Band | real 5.8 GHz (5345–5945 MHz tunable) | 2.4 GHz scaled mock-up of 5.8 GHz (see Band profiles) |
| Sample rate | 80 MS/s (`RATE` 0–5: 80/40/20/10/8/4) | 40 MS/s (`RATE` 0/1/2: 80/40/16) |
| Usable span | 40 MHz | 11.3 MHz |
| Profile | `c5-race` | `s3-race24` |

The C5 takes channels in 5345–5945 MHz (`tune_lo_khz`/`tune_hi_khz` in
`profile.c`): bands A, B, E, F, R and low band L (5362–5621 MHz; L is untested
on hardware and has no spur list or power calibration). The S3 maps channels
into its scaled band, which has no room for L.

## ADC rate on the C5

The PHY itself runs 5 GHz at ADC rate 0 with no decimation filter, and only
above 5830 MHz at rate 1 with RX filter mode 8 (`phy_rfpll_set_adc_rate`).
`adc_path_set` (`radio_c5.c`) puts every 5 GHz LO on rate 1 + mode 8 after
each tune:

- Aliases from 50–60 MHz off the LO drop below the noise (24–30 dB down at
  rate 0).
- The odd 80 MHz board spurs (5680, 5840 MHz) disappear, at the same SNR.
- The cost is the skirt R7/R8 always had: −3 dB at ±24 MHz, ~0.8 dB at a pair
  channel (claude-log.md, "The 5830/5831 MHz skirt").

The analog filter code (`FILTER`) does not change the ADC rate.

## Tuning and calibration

- `RECALMODE CACHE` (C5 default): each LO is calibrated once and restored on
  later visits. On the S3 it behaves like `EVERY`.
- `TUNESKIP` bit 0: retune only the PLL between full tunes. On the C5 a full
  tune only follows a calibration (including one after PHY tracking); on the
  S3 also every 200 ms. Bit 2 (skip the gain re-apply) is wrong on the C5:
  +27 dB.
- Each hop tunes the next hop's LO right after its capture, so the settle
  runs during the DSP.
- `PHYIDLE` (debug): powering the radio down in throttle waits. The first
  power-down raises the gain ~1–2.4 dB until a reboot (claude-log.md).
- Level jumps behind a powered VTX: `REGWATCH` exists to chase them (claude-log.md,
  "Level jumps behind a powered VTX").

## IQ correction

`IQCORR 1` (default) applies a digital IQ imbalance correction before the
FFT. It removes the mirror image of strong signals, e.g. R1 showing on R2 in
pair mode. Coefficients are worked out once per capture; cost in
[claude-performance.md](claude-performance.md).

## Board spurs

Masked in `METRICS FULL` (`SPURS?` lists them); `METRICS RSSI|SNR` do not
mask them: at `FFT 128` the mask would cover ~1.9 MHz of R8 on the C5, and
the unmasked spur adds ~2 dB to the empty channel. The simulator models the
C5's measured spurs.

## 2.4 GHz band (C5)

A lone `CHANNELS` entry in the profile's ISM range (`ism_lo_khz`/`ism_hi_khz`,
2400–2500 MHz; real frequencies, not mapped like the S3's scaled band) makes
the plan two LOs, 2420 and 2460 MHz (`ism_los_khz`), each ±40 MHz at 80 MS/s,
with no channels measured (`nch` 0 in every hop; `planner.c`): spectra only,
~130 rotations/s at the default FFT. The UI sends `CHANNELS 2G4=2440`; any
other entry alongside it answers `ERR channels`, and so does the S3.

- `radio_c5.c` runs a full channel setup on every 2.4 GHz tune (the PLL-only
  retune is 5 GHz only), and a band change forces a full tune.
- One calibration at 2440 MHz serves both LOs (`RECALMODE CACHE|ONCE`; the
  cal cache is 5 GHz only).
- `adc_path_set` leaves the PHY's own 2.4 GHz ADC rate and filter mode.
- The analog filter is still the profile's (`FILTER 0`): flat to about
  ±28 MHz from each LO on hardware (2026-11-07), so the stitched band is flat
  over 2395–2485 MHz.
- Board spurs (in `c5_spurs_khz`, ticks in the panorama; nothing to mask, no
  channels are measured): 2400, 2440, 2480 MHz (40 MHz multiples) and 2448,
  2496 MHz (48 MHz crystal harmonics). 2496 is the strongest (~22 dB over the
  floor in 19.5 kHz bins, still 15 dB in LO 2460's roll-off). claude-log.md,
  "2.4 GHz band on the C5".
- A frequency-hopping signal in the 2420–2460 MHz overlap shows at the same
  frequencies from both LOs (not mirrored; checked on hardware).
- No 2.4 GHz power calibration. Lap timer seats stay 5.8 GHz only.

## Gain and levels

- Default `GAIN MANUAL 45` in both modes, from gain sweeps with a 25 mW VTX at
  0.9 m and no antenna on the board (claude-log.md, "Gain sweep").
- The ADC noise in a ±5 MHz RSSI window sits at about −59 to −62 dBFS at any
  gain up to ~40; level codes (0.25 dB, dBFS = code / 4 − 63.75) ~13–21 there,
  ~21–35 at 45, ~27–41 at 50, ~65 at 60. At manual gain 60 the noise reads
  codes ~79–83 in lap timer mode, drifting with temperature.

## Power calibration (dBFS → dBm)

`CALIBRATION` in the web UI (`model/power.ts`): dBm at the board's input −
dBFS at gain 0, by MHz. Only `c5-race` has one: R1–R8, about ±1 dB with a
single C5 (2026-10-19; claude-log.md, "Power calibration"). It was made at ADC
rate 0; R1–R5 are lowered 0.5 dB for rate 1, an estimate until it is redone
with `tools/powercal.py`. Over range above −5 dBm at the input. Attenuators
often differ from their rating: a "30 dB" chain measured ~25 dB at 5.8 GHz.
