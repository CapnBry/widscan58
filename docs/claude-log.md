# Widscan58: development log

Dated findings, oldest first: the evidence the other docs cite (by bold
title). Current state: [../CLAUDE.md](../CLAUDE.md) and `docs/claude-*.md`.
Full measurements (and the old PLAN.md) are in git history.

**Designed but not built:** IMD/step-on statistics (a channel going
occupied → label other channels' changes as IMD3/IMD5, leakage or desense;
step the gain down X dB to tell our front end (~3X) from over the air (X));
gain → dB table (`CALGAIN`), per-LO flatness EQ (`CALFLAT`), auto-ranging
gain; background panorama sweep.

**Open:**
- First calibration after boot is bad about half the time on the C5 (~20 dB
  image rejection, Q ≈ 1.2 × I; `RECAL` fixes it). `IQCORR` hides it from
  the scanner, not from `RAWIQ`.
- S3: builds with the shared code but not rerun on hardware since 2026-10;
  tunes without `phy_get_lock()` (the C5 hang below can happen there).

## Log

**Status (2026-10-06, S3).** FFT accuracy: S16R is within 0.1–0.3 dB RMS of
float on noise; next to a strong signal weak bins read 1–1.4 dB low. USB
writes chunked to 4 KiB (the driver drops larger ones). Code placement: from
flash, hop times moved ~10 % between builds with no code change (fixed by
IRAM, 2026-10-13).

**Open: flashing reliability (S3).** Uploads sometimes fail mid-image and
leave it unbootable. Recovery: hold BOOT, tap EN, `tools/flash.sh --manual`
(`--before no-reset --after watchdog-reset`). Root cause unknown.

**C5 bring-up (2026-10-08).** Heap is ~125 KB once the capture bank is
reserved: S3-sized link buffers made `esp_wifi_init` fail. Boot failures now
print `ERR boot …` instead of reboot-looping. Rev v1.0 USB-reset wedge: ROM
hangs if UART0's clock is gated; `app_main` ungates it.

**DSP on the C5 (2026-10-08).** No FPU: PSD, metrics and spectrum are integer
(table log2 instead of `log10f`); S16R is a rounded Q15 radix-4 kernel in
IRAM. 12.2 → 3.6 ms/hop. The capture bank's lower 64 KiB survives captures
and holds DSP buffers/tables (`radio_dsp_region`). Tried, not kept: merging
FFT stage 1 into windowing and exact j = 0 butterflies (~50 µs total).

**Capture latency on the C5 (2026-10-08).** `adctrig` spent 1.65 ms on one
access to 0x600a20b4 (unclocked block, ~840 µs bus stall). `radio_capture`
drives the dump registers directly: 1.79 → 0.13 ms.

**Calibration on the C5 (2026-10-08).** `ONCE` lets DC offset grow with
distance from the cal LO (up to 73 counts) and gives raised-floor bursts on
some LOs; `EVERY` costs ~41 ms. `RECALMODE CACHE` saves the RX IQ (+222) and
DC tables (+384, +912) per LO and restores them: DC as good as `EVERY`, RSSI
sd 0.3–0.45 dB vs up to 3.5 dB with `ONCE`.

**PHY tracking on the C5 (2026-10-10).** The 1 Hz PHY tracker recalibrates RX
at its own reference channels after a 30-unit temperature change. Unlocked,
our calibration interleaved with it hung the scanner. Now `radio_tune` holds
`phy_get_lock()` and a `--wrap` of `phy_set_rx_gain_cal_dc` detects tracker
calibrations and invalidates the cache.

**Image rejection vs IQ calibration on the C5 (2026-10-10).** Per-LO IQ:
24–34 dB; startup-only IQ (esp-sdr's policy): ~20 dB. In GROUP a strong R1
puts a ghost in R2 (its image lands in R2's window). Digital correction from
per-capture moments (`IQCORR`, default on) gives 49–58 dB.

**Lap timer mode (2026-10-10).** RotorHazard's nodes take a running median of
255 reads (~255 ms); `lap.c` does the same. Level codes are 0.25 dB (0.5 dB
codes never went below 130: ADC noise is ~1 count).

**PLL-only retune on the C5 (2026-10-13).** Between full tunes a hop runs only
the frequency-dependent parts of `phy_chip_set_chan` (`pll_retune`) and
replays a recorded gain table plus the AGC max gain (replaying entries alone
read 2–5 dB high). Matches a fresh build bit for bit; levels within
0.1–0.3 dB of a full tune. Tune 607 → 299 µs. Every tune clears the manual
gain force bit, so `TUNESKIP` bit 2 reads +27 dB.

**Tune time on the C5 (2026-10-08, 2026-10-23).** Channel setup ended in a
redundant 300 µs `ets_delay_us` (the PLL cal check follows) and rebuilt the TX
gain table: both skipped via `--wrap`. The PLL-only tune (~225 µs) is now
analog I2C (~90 µs) and fixed delays (~54 µs) inside libphy; ~25 µs is ours.
The settle is fully hidden behind the DSP.

**Periodic full tunes (2026-10-23).** With none for 10 minutes the gain tables
matched a fresh build bit for bit and levels stayed within ±0.12 dB; the table
build reads no temperature. Now a full tune runs only after a calibration.

**RSSI smoothing (2026-10-23).** At small FFTs the rotation rate is 6×
higher, so a per-update EMA weight smoothed 6× less. Now time constants:
RSSI 100 ms (0.1–0.3 dB scatter at every FFT size), clear floor 2 s.

**Peak, center and OBW (2026-10-08).** A 51 µs capture is shorter than one
video line, so per-capture values scatter by ~1 MHz; they are time-averaged.

**Board spurs on the C5 (2026-10-08).** LO sweep, dummy load: 5600, 5712,
5760, 5920 MHz (80 MHz multiples and 48 MHz crystal harmonics) masked; 5920
sits in R8's window, 5760 near R4. 5680/5840 vanished with ADC rate 1 (below).

**2.4 GHz band on the C5 (2026-11-07).** Two LOs (2420, 2460), flat over
2395–2485 MHz. Spurs (medians over many captures): 2400, 2440, 2448, 2480,
2496 MHz.

**The 5830/5831 MHz skirt (2026-10-21).** Above 5830 MHz the PHY sets ADC rate
1 with digital filter mode 8 (`phy_rfpll_set_adc_rate`); below, rate 0 with
no anti-alias filter: a VTX 50–60 MHz from the LO aliases only 24–30 dB down.
The skirt is digital, so it costs level (~1 dB at ±18–19 MHz), not SNR. Rate
1 + mode 8 on every LO (`adc_path_set`) removes the aliases and the
5680/5840 spurs. Switching the rate only around a capture loses 4–8 dB.
R8 (above esp-sdr's validated 5895 MHz) tunes and works.

**Gain sweep (2026-10-16, antenna on 2026-11-02).** 25 mW VTX at 0.9 m: above
~25 the gain index is ~1 dB; above ~45 receiver noise rises with the signal,
so margin flattens at ~30 dB from ~55 up. Antenna adds ~13 dB. At 45:
weakest channel ~26 dB margin, strongest ~19 dB below clipping; 400 mW
compresses before clipping at 45–50. Default 45 in both modes.

**Power calibration (2026-10-18).** C5 is linear. Moving the cable chain
swung readings up to 14 dB (the VTX's u.FL); redone below.

**Power calibration, repeat (2026-10-19).** Chain fixed in place: offsets at
gain 0 (dBm − dBFS) R1–R8 27.9 … 25.2, now `CALIBRATION`. The VTX heats:
later channels in a run read up to ~0.8 dB low. A powered C5 transmits at
boot (+6 dBm peak) and weakly on `RECAL`: don't reset it near the meter.

**Level jumps behind a powered VTX (2026-10-19).** Single captures +15 to
+42 dB, often clipped, only with the VTX powered (even in pit mode). Not
PHY tracking, no register changes: energy reaching the input, likely
conducted. Not isolated. The power meter leaves clipped captures out.

**Rotation throttle and radio power-down (2026-10-17).** RF is ~60 mA of
~90 mA. `PHYIDLE` saves ~12 mA at 1100 rotations/s (depth 4). Open: after
the first power-down the gain reads 1–2.4 dB higher until a reboot.

**Scanner yield (2026-10-26).** A per-20 ms `vTaskDelay(1)` made ~9 % of
rotations late. The task now yields once a second (100 µs on the throttle's
timer) unless the throttle blocked, and at once if the timer task is ready.

**Idle power on the C5 (2026-11-14).** Radio off + CPU on the 48 MHz crystal:
~14 mA vs ~91 mA. Light sleep is unavailable with USB. Trap: leaving the PLL
gates its output, and a USB reset then hangs the bootloader; `radio_sleep`
holds a reference on it.

**Marshal page laps (2026-11-29).** RotorHazard's marshal page recalculates
laps from the peak/nadir history; ours carried only the exact peak and
dropped entries when full. Now a crossing's top peaks take the plateau
level and a 16-entry queue merges its shallowest wiggle. Race tests: every
lap within 1 ms of live, except passes peaking exactly at EnterAt
(RotorHazard's `>`). `READ_LAP_EXTREMUMS` is timed from the preceding
`READ_LAP_PASS_STATS`.

**Partition table for OTA (2026-11-29).** The 2026-11-06 layout (two 1.5 MB
slots, nvs unchanged, storage 896 KB), chosen because the alternative's
flash coredump didn't fit static RAM. Update protocol and rollback not built.

**Issue #1: history stalls (2026-12-05, 2026-12-07).** A crossing that never
ended, or a quiet floor, sent no history. Now a crossing is held at most 5 s
(`LAP_HOLD_MS`; 2 s cut real slow passes), and with nothing queued the peak
or nadir in progress is sent once 1 s old. The pass age is 16-bit ms, so a
crossing over 65 s wraps it (as RotorHazard's nodes).

**Display: monitor UI cost (2026-12-14).** CYD: half of each complete update
was value tags redrawn by neighbouring invalidations; fixed (tags below the
graph, no ext draw size), and the average line became an integer falling
peak. ~31 → ~13.7 ms per complete update at the default SPEC, ~10.4 ms at
`SPEC 1 96`. Power meter page: ~61 → ~33.5 ms (single-precision `pow`,
no `lv_obj_align_to`).

**Web UI: offline start (2026-12-14).** Cache storage is per origin:
fnb48-web's worker on the same origin deleted our caches. Fixed in both;
our worker refills `FILES` if `index.html` is missing. Manifest `id` must be
`/widscan58/` (`./` resolved to the whole origin).

**NM-CYD-C5 (2026-12-17).** Full redraw ~120 ms: the UI shares a core and
priority with the scanner; LVGL rendering with 12-row buffers (38 ms) is the
cost, not the 40 MHz bus (31 ms/frame). Draw buffers in PSRAM: 2× slower.
UI passes between rotations (rotation hook): monitor R1–R8 `SPEC 1 96`
~24.5 rotations/s, each a complete update (pass ~22 ms, ~54 % of the core),
against ~13.7 complete updates/s at `SPEC 2` interleaved. `SPEC 1` now sends
a spectrum every hop. Lap timer mode skips the pause (it held the scan
17–19 ms per lap screen update): 359–370 sweeps/s, longest gap ~6 ms.

**S16R only (2026-12-17).** Other FFTs, `FFTTYPE`, `FFTEVAL` removed. C5:
static RAM free 8 → 1,688 B, heap +7.3 KB, same hop. psd's buffers and the
scanner scratch then moved into the bank's DSP area: free heap 28.0 → 45.5 KB,
hop unchanged (4.05 ms, 61 rotations/s). Channel states and spectrum codes
followed (`scan_bank_t`, `sp->bank`): 48.8 KB free, hop unchanged. Then the plan, IQ
state and the two log2 tables (static RAM free 2,576 B): 50.1 KB free.

**Bank access during a capture (2026-12-17, C5).** Temporary probe in the
dump's wait loop and after the dump (bank still the modem's), all six rates,
4096 and 16380 samples, 15,600 captures: all ~6.3 M CPU reads of the bank
(free lower half, live gain/cal/DSP words, upper-half tail, guard and sample
words) returned one of four fixed words chosen by address bits 3:2
(0x265735ea, 0x47aa90e7, 0x9c8d8a21, 0x10875e0a); all ~6.3 M writes were
dropped, landing nowhere else in the bank or the capture. No fault, no
stall (5 cycles, as the heap). Captures unaffected: no fill/guard errors,
same power and DC as probe-off controls, elapsed +1–3 µs (loop exit
latency). So the bank holds only data of the task running the capture.

**NM-CYD-C5 draw buffer size (2026-12-18).** Two buffers of N rows, resized
at run time in one image; 1.25 KB of internal heap per row. The only step
is at 14 rows, in power meter mode: 2 flushes per changed card instead of 3.
Cost per screen update, scanner running:

| rows | KB | monitor | lap timer | power, 8 cards | full redraw |
|---|---|---|---|---|---|
| 8 | 10 | 19.7 ms | 22.4 ms | 159 ms | 127 ms |
| 12 (before) | 15 | 18.9 | 19.0 | 143 | 98 |
| 14 (now) | 17.5 | 18.6 | 17.0 | 129 | 94 |
| 20 | 25 | 18.1 | 17–22 | 130 | 84 |

Lap timer runs vary by ±2 ms or more. Without the scan's share of the core
(UI at priority 5) the 8 cards take ~67 ms at 12 rows, ~55 at 15. Simulator,
up to 2×60 rows: no gain over 14 in power meter mode, under 1 ms in the
others. One buffer is slower than two of half its size. At 14 rows: 43.9 KB
free, lowest since boot 16.0 KB (12 rows: 46.5 / 18.5).

**One image for the C5 displays (2026-12-30).** The NM-CYD-C5 and the
NiceMCU run the same firmware; pins and drivers come from a flash partition
(display/CLAUDE.md, "C5 board configuration"). Against the `nmcyd` image
before: app 1,597,456 → 1,617,328 B; static RAM left below the RF bank
3,296 → 3,264 B. With the I2C driver's interrupt handler in IRAM (its
default) it was 2,496 B: the handler is 742 B, so it is in flash
(`CONFIG_I2C_MASTER_ISR_HANDLER_IN_IRAM` off). `g_hw` is in PSRAM with the
rest of `libdisplay_ui.a`'s `.bss`. The NiceMCU's draw buffers go from 12 to
14 rows (2.5 KB of internal heap). Run on the NM-CYD-C5 (flashed with
PlatformIO over the previous image): configuration and stored touch
calibration loaded, 33 updates/s in monitor mode and 44.1 KB of internal
heap free (lowest 16.2), as before. Flashed from the web page too,
including after Erase flash. Not run on a NiceMCU.
The display's settings now load across versions that only add fields.
