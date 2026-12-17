# Widscan58: development log

Dated measurements, investigations and decisions, oldest first, as they were
written. Entries describe the state at their date and are not updated: later
entries and the other docs supersede them. The current state is in
[../CLAUDE.md](../CLAUDE.md) and the `docs/claude-*.md` files; cite an entry
by its bold title (e.g. claude-log.md, "Gain sweep").

This file was PLAN.md, the original design and plan, until 2026-11-20. Its
design sections now live, rewritten to match the code, in:

| Old section | Now |
|---|---|
| §1 What esp-sdr gives us | [claude-rf.md](claude-rf.md), "The esp-sdr capture path" |
| §2 Band profiles (§2.1 C5, §2.2 S3 mock-up) | [claude-rf.md](claude-rf.md), "Band profiles" |
| §3 Repository layout | [../CLAUDE.md](../CLAUDE.md), "Software architecture" |
| §4.1 Build, §4.2 Boot | [claude-firmware.md](claude-firmware.md), "Build", "Boot and host protocols" |
| §4.3 LO planner, §4.4 calibration cache, §4.5 DSP, §4.7 tasks | [claude-firmware.md](claude-firmware.md), "Design" |
| §4.6 Gain | [claude-rf.md](claude-rf.md), "Gain and levels" |
| §4.9 Wire protocol | [claude-cli.md](claude-cli.md); frames in [claude-firmware.md](claude-firmware.md), "Frames" |
| §5 Web UI design | [claude-webui.md](claude-webui.md), "Design" |
| §6 Phases, §7 Risks and open questions | dropped (done or obsolete) |

**Designed but not built** (from the original plan; none of it is in the
code):

- **IMD / step-on statistics** (§4.8): detect a channel going empty →
  occupied; compare every other channel's RSSI, floor and clear floor before
  and after; label each change as a predicted IMD3/IMD5 hit (2f_i − f_j lands
  exactly on another Raceband channel, and on the S3 mock), adjacent-channel
  leakage, broadband desense or unexplained; tell over-the-air products from
  our own front end by stepping the gain down X dB for a few hops (ours drop
  ~3X dB, over-the-air ones X dB); accumulate a source → victim matrix
  (count, mean, p50, p90, max) and an event log, with `EVENT` frames and a
  heat-map view in the UI.
- Gain → dB table (`CALGAIN`), response flattening per LO (`CALFLAT`),
  auto-ranging gain.
- A background panorama sweep (`PANO`) of the whole band.
- An S3 alias-emulation profile (halfband ÷2 in software) and a `testgen`
  env (a spare ESP32 transmitting tones at the scaled channel centers).
- A boot-time PHY library version check (`ERR phy_abi`).
- An esp-sdr command shim so esp-sdr's own browser viewer could use our
  firmware.
- Moving the S3's DSP to its second core.

Older entries call lap timer mode "RotorHazard mode" (renamed 2026-10-25) and
use § numbers from the table above.

## Log

The log started on 2026-10-06 as "Status".

**Phase 0-S3: done.** **Phase 1: done**, apart from firmware host unit tests. **Phase 2: done.** **Phase 3: mostly done** (no IMD view yet).

Measured on the ESP32-S3 Micro (4 MB flash, 2 MB PSRAM, native USB only):

| Item | Result |
|---|---|
| Toolchain | pioarduino 55.03.312-1 / ESP-IDF 5.5.5. Every S3 PHY function used is instruction-identical to esp-sdr's pinned IDF (`tools/check_phy_abi.sh`). 55.03.39 fails with PlatformIO Core 6.2 (SCons 4.8.1 vs 4.11.1 conflict). |
| Spectrum orientation | Conjugated (RF above the LO shows at negative baseband) confirmed with LO-offset captures. Profile default `iq_conjugate = true`. |
| Filter code 60 | Flat to about ±6.5 MHz, roughly -10 dB at ±8 MHz, so about 13 MHz as designed. |
| Board spurs | 2400.0, 2440.0, 2480.0 MHz (40 MHz crystal harmonics) and 2448.0 MHz (likely 48 MHz × 51, USB). Fixed in RF, found by LO sweep. Masked per target (`SPURS`), flagged `SPUR`. No LO-relative spurs. |
| Tuning accuracy | 2448 MHz spur measured within 1 kHz of its expected offset from every LO. |
| Tune cost | Full sequence 1.2 ms. PLL offset only (`set_rf_freq_offset`) 0.9 ms, which is now the default, with a full tune at least every 200 ms. Channel setup resets RX gain to AGC, so a full tune must re-apply it. |
| DSP | esp-dsp float FFT 0.41 ms per 1024 points. Bit-reversal pass removed (shifted index table). Per hop: prep 0.6 + FFT 1.65 + power 0.26 + metrics 0.46 + spectrum 0.52 ms. |
| Hop / rotation | About 4.6 ms per hop. **About 51–55 rotations/s = 51–55 RSSI updates/s per channel with all 8 enabled** (4 pair LOs). |
| Profile defaults | 4096 samples @ 40 MS/s, 4 × 1024-pt Welch (39 kHz bins), passband ±6.77 MHz (C5 ±24 × k). 2048-pt FFTs halve the hop rate. |
| ADC level | At gain 60, receiver noise is about 3–4 counts RMS of 512 (ADC quantisation is well below that). Wi-Fi bursts reach about -10 dBFS without clipping. |
| Link | 0 CRC errors. About 77 KiB/s with 256-bin spectra every hop. USB writes are chunked to 4 KiB (the driver drops larger writes). |
| Web UI | 16/16 headless checks pass against both the simulator and the real board (via `tools/serial_bridge.py`): commands, plan changes, raw I/Q, light/dark, 390 px width. |

**FFT comparison (2026-10-06).** `FFTTYPE R2|R4|S16|S16R`, `FFTEVAL SYNTH|LIVE` runs every FFT on identical samples.
- **R4 (radix-4 float)** was briefly the default. It matches R2 to within 0.01 dB on every bin and the FFT is 30 % faster (1.15 vs 1.64 ms per hop).
- **S16R** is esp-sdr's rounding-corrected S3 16-bit FFT with block-floating-point input scaling. The FFT takes 0.27 ms per hop.
  - Noise-only and live captures: per-bin error vs float 0.10–0.28 dB RMS, floor bias −0.1 to −0.2 dB, spur level and tone-to-spur range equal to float.
  - With a strong signal in the same capture (−10 / −3 dBFS), weak bins read 1.0–1.4 dB low (1.3–2.6 dB RMS). This is inherent to a 16-bit FFT and matters for step-on/IMD measurement next to a strong VTX, S16R is now the default anyway (see below); use `FFTTYPE R4` for step-on/IMD work.
- Plain esp-dsp S16 (truncation bias) is worse in every case. Keep it only for comparison.
- FFT tables load on demand: free heap is 62.8 KB with R4, 97.5 KB with S16R (it was 35 KB with everything loaded).
- **Open: bursty long tunes.** 13–20 % of hops take ≥ 3 ms to tune, in bursts (6–60 ms apart, then quiet for several seconds), on every LO. Promiscuous mode is not the cause. Probably pre-emption on core 0; this costs about 15 % of the rotation rate.

Open items:
- Firmware host unit tests (`pio test -e native`) for planner, metrics and frame encoding: not written yet.
- Per-LO calibration cache (§4.4): not needed at current hop rates; revisit on C5.
- Faster FFT (sc16 SIMD as in esp-sdr) if more hop rate is wanted.
- Gain → dB table (`CALGAIN`), flatness EQ (`CALFLAT`), auto-ranging: Phase 4.
- IMD/step-on statistics (§4.8): not started.
- Alias-emulation profile: not started.
- ~~Re-verify Web Serial in a real browser~~ Done (2026-10-06, Chrome via Claude in Chrome): auto-reconnect from the stored grant, 12/12 in-page checks, 20 s sustained at about 77 KiB/s with 0 CRC errors and no break events. A firmware `REBOOT` keeps USB connected; the UI now re-syncs settings when it sees `READY`.

**Update (2026-10-06, evening).**
- **Default FFT is now S16R** (rounded 16-bit FFT with block-floating-point scaling). Caveat: with a strong signal in the same capture, weak bins read about 1–1.4 dB low. Switch to `FFTTYPE R4` for step-on/IMD measurement.
- **R4 tables are allocated at boot and kept** (16 KB, sized for 1024 points), because after boot the heap is too fragmented to find a 16 KB block. Other FFT tables load on demand. A failing PSD now reports `ERR psd <err> fft <type>` once per configuration, instead of the scanner going silent.
- **Tune skip:** when the next hop uses the same LO (one channel enabled, or one pair-mode LO), `radio_tune` skips the PLL reprogram and settle delay. The 200 ms safety full tune and recalibration still run.
- **Display spectrum default:** every 4th hop, rotating through the LOs.

Measured timing (S16R default, spectrum every 4th hop, 8 s per row):

| FFT | Enabled | Hops/s | Updates per channel | Tune median / mean | Capture | DSP | Free heap |
|---|---|---:|---:|---:|---:|---:|---:|
| S16R | all 8 (4 LOs) | 255–261 | **64–65 /s** | 835 / ~1400 µs | 168 µs | 2.21 ms | 80 KB |
| S16R | S1 only (1 LO) | 445 | **445 /s** | 3 / 25 µs | 176 µs | 2.03 ms | 80 KB |
| S16R | S1+S2 pair (1 LO) | 430 | **430 /s each** | 3 / 25 µs | 177 µs | 2.14 ms | 80 KB |
| R4 | all 8 | 227 | 57 /s | 822 / 1286 µs | 168 µs | 2.84 ms | 80 KB |
| R4 | S1 only | 344 | 344 /s | 2 / 28 µs | 175 µs | 2.66 ms | 80 KB |
| R2 | all 8 | 202 | 51 /s | 806 / 1331 µs | 169 µs | 3.32 ms | 68 KB |
| R2 | S1 only | 293 | 293 /s | 2 / 29 µs | 174 µs | 3.13 ms | 68 KB |

- With one LO, the hop is capture plus DSP only, so the FFT type sets the rate directly.
- With 4 LOs, the bursty long tunes (≥ 3 ms on 13–20 % of hops) cost about 15 % of the rate. Still open.

**Open: flashing reliability (S3).** Uploads sometimes fail partway through (`No more data to read`, `MD5 mismatch`, `written flash region is empty`).
- A failure after the erase step leaves the board unbootable: the ROM prints `invalid header: 0xffffffff`.
- Reliable recovery: hold BOOT, tap EN, release BOOT, then `esptool --before no-reset --after watchdog-reset write-flash …` (`tools/flash.sh --manual`).
- An RTS hard reset does not exit download mode; use `--after watchdog-reset`.
- The `BOOTLOADER` command left the board unresponsive (not in usable download mode) on its only test.
- `tools/flash.sh` (SCAN STOP, then usb-reset) also failed mid-image on its only test.
- Root cause unknown. Next step: check the kernel log for re-enumeration and the ROM reset reason during a failure, and whether the chip resets while idle in download mode (watchdog) versus only during writes (power).
- Last state: the board may be unbootable after that failed `flash.sh` run. Reflash it with BOOT + EN first.

**C5 target (2026-10-08). Runs on a Seeed XIAO ESP32-C5 (chip rev v1.0, 8 MB flash), scans R1–R8, and passes the headless web suite.**

What exists:
- `pio run -e esp32c5` builds without warnings (board `esp32-c5-devkitc-1`, 4 MB, same pioarduino / IDF 5.5.5 as the S3). All 14 C5 PHY functions the backend calls are instruction-identical between esp-sdr's IDF pin and IDF 5.5.5 (`tools/check_phy_abi.sh esp32c5 25fe69f9... v5.5.5`).
- `src/radio/c5/radio_c5.c`, ported from esp-sdr's `families/c5_c6_c61/receiver.c`:
  - Capture: `adctrig(n-1, 0, 0, 2*rate_code, ...)` into 0x40830000, with fill-word and overrun-guard checks. Rate codes 0–5 = 80/40/20/10/8/4 MS/s.
  - The SRAM ownership bit hands the modem the whole 128 KiB bank 0x40820000–0x40840000, so the bank is reserved from the heap and `sram_guard.ld` fails the link if static sections reach it. Static RAM currently ends at 0x4081b9c8 (about 18 KB of headroom).
  - Tuning: `phy_set_chanfreq(mhz, 1)`, whole MHz only (`radio_caps()->lo_step_khz = 1000`). PHY channel mode 1 is the wide analog path. Mode 0 (11–23 MHz) is not exposed.
  - Calibration: `recal_c5.c`, esp-sdr's C5 `rx_recalibrate` (fresh DC/IQ at the LO, then the gain table), with `--wrap=phy_chip_set_chan_ana`.
  - Filter: BBTOP 0x67 host 1 regs 6/7, applied only around a capture. In mode 1, code 0 is about 48 MHz and code 60 about 22 MHz (esp-sdr curve).
  - Gain: `force_rx_gain`; the maximum index is read from 0x600a702c (< 90).
  - `BOOTLOADER` sets `LP_AON_FORCE_DOWNLOAD_BOOT`.
- Shared code:
  - Profiles carry a `target`. The firmware uses the profile for its chip (the `PROFILE <name>` switch was later removed: each chip has only one). The `c5-race` values match the web simulator.
  - `radio_caps_t` has 6 rate slots and `lo_step_khz`. `RAWIQ` and `FFTEVAL LIVE` reject LOs that are not a multiple of it.
  - The link and command tasks were pinned to core 1; they now use the last core (core 0 on the single-core C5).
- FFT: the S3's S16R kernel is Xtensa assembly. Other targets use `dsp/fft_r4_sc16.h`, a rounded Q15 radix-4 kernel (see the DSP section below). The C5 has no FPU, so R2/R4 run in software floating point.
- `tools/flash.sh` takes `RX_ENV=esp32c5` and writes the C5 bootloader at 0x2000.

Bring-up on hardware (XIAO ESP32-C5, 2026-10-08):
- **Boot loop, fixed.** `esp_wifi_init` failed with `ESP_ERR_NO_MEM` and `app_main` aborted before `READY`, so the web UI never connected. The C5 heap is only ~125 KB once the capture bank is reserved, and the S3-sized link buffers (72 KiB queue + 16 KiB USB TX) took most of it. The C5 now uses a 36 KiB queue and 4 KiB of USB TX, and `PSD_MAX_FFT` is 1024 (`FFT` rejects 2048). Free heap while scanning was about 11 KB at that point; see the DSP section for where it went.
- Boot steps after `link_init` use `BOOT_CHECK`: on failure the board prints `ERR boot <step> <error> heap=… largest=…` every second and keeps draining USB RX, instead of reboot-looping silently.
- **Web Serial "The device has been lost" after a tool used the port:** pyserial (so esptool too) leaves the tty at VMIN=0, termios state outlives the close, and Chrome 153 reads a 0-byte non-blocking read as `DEVICE_LOST` (Chromium main now forces VMIN=1 on open). The failed session also kept the port open, so the retry said "Connection failed". Only a re-enumeration (RESET) cleared it. Our tools now leave VMIN=1 (`tools/ttyfix.py`, `flash.sh`), and the UI closes the port after a fatal read error. This happened on the S3 as well.
- `RAWIQ` was capped by the link queue: `STATUS` reported `rawiq_max` (9180 on the C5, 16380 on the S3), the command refused more (`ERR rawiq_args`), and the UI disabled larger sizes. RAWIQ frames wait up to 500 ms for queue space (`link_frame_wait`); before that, an 8192-sample capture sometimes failed with `ERR link_full`. Since 2026-10-11 RAWIQ goes out as 1024-sample chunks (each waits for queue space; the samples stay in the capture aperture meanwhile), so `rawiq_max` is the capture buffer (16380) on both targets and the C5 queue is 16 KiB instead of 36 KiB. Free heap while scanning went from ~18 KB to ~39 KB.
- **USB reset wedge on rev v1.0 silicon, fixed.** The ROM loops forever after a USB Serial/JTAG (RTS) reset if UART0's clock is gated (esp-idf#18089, IDFGH-17050). IDF 5.5.5 avoids the gating only when USB Serial/JTAG is the *console*. Ours is off (the binary protocol owns the port), so `app_main` turns the UART0 clocks back on. Before the fix, esptool auto-reset failed (`Write timeout`), and closing the port (the UI or the bridge disconnecting) left the board dead until RESET was pressed. Now `pio run -t upload` / `tools/flash.sh` work hands-free, and open/close cycles are fine.
- Capture: all six rate codes complete. A 48 MHz-crystal harmonic at 5856 MHz shows up at LO+19 MHz (80/40 MS/s) and folds to −1/−1/+3/−1 MHz at 20/10/8/4 MS/s, as expected. The lower rates are plain decimation with no anti-alias filter. That spur's sign confirms `CONJ 1` for the C5 too. Other narrow spurs seen while scanning: 5664 and 5760 MHz (also 48 MHz harmonics), plus lines near 5840 and 5920 MHz. The LO sweep below supersedes this list. 5 GHz Wi-Fi is visible around 5860–5915 MHz.
- Hop timing at bring-up, all 8 channels in pair mode: 15.3 ms/hop (15 rotations/s) against the 2.5 ms target.
  - Tune: 1.1–1.4 ms, almost all `phy_set_chanfreq`. `TUNESKIP 2` saves only ~40 µs. `TUNESKIP 4` raises the floor by 21 dB: as on the S3, channel setup resets the gain, so the re-apply stays.
  - Capture: 1.88 ms. About 1.73 ms of that is per-capture latency inside `adctrig` before the done bit (bit 18 of 0x600a9004) sets. The sample count adds only ~10 ns/sample, and fill, filter and restore add < 0.1 ms. A second capture right after the first (no retune) takes the same 1.73 ms, so it is not a post-tune settle. The loop around the done bit is a plain busy-wait; the delay is in the dump engine's setup (0x600a9018 fields?). Driving the capture registers directly, as the S3 backend does, is the likely fix.
  - DSP: 12.2 ms (PSD 8.7: prep 1.1, FFT 3.1, power 3.4; metrics 3.0). Soft float everywhere.

**DSP on the C5 (2026-10-08): 12.2 → 3.6 ms per hop; 15 → 36–39 rotations/s; heap 11 → 30 KB.**
- The PSD is integer: `psd_result_t.p` is `uint32_t` power per bin, with one float `scale` for the result. S16/S16R accumulate `|X|²` without floats. Each segment's block-floating-point shift sets an exponent, and the accumulator is rescaled once if a later segment needs a coarser unit, so nothing overflows (bound: `|X/N|² ≤ 2^29`; headroom bits beyond 4 segments). R2/R4 still accumulate floats, then quantise once with the strongest bin at 4e9: 96 dB of range, and the 4e9 (not 2^32) keeps the peak from rounding past `UINT32_MAX`.
- Metrics run on the integer bins: precomputed bin ranges, `uint64` sums, an integer quickselect for the floor and integer centroid/OBW. Floats appear only once per channel. `metrics_db` is a table-driven log2 (~1e-4 dB) instead of soft-float `log10f`, which cost thousands of cycles and ran ~20 times per hop. The EMA uses the linear RSSI directly, and the centroid threshold ratio is precomputed per configuration. A host test against the float metrics on 20 000 random PSDs: with a signal (SNR ≥ 6 dB), RSSI within 0.0001 dB, floor within 0.002 dB, centroid within 52 Hz, flags identical.
- Spectrum codes come from an integer log2 (98.4 % identical to the float codes, the rest ±1 code = 0.5 dB).
- S16R on the C5 is `dsp/fft_r4_sc16.h`, a rounded radix-4 DIT kernel: half the stages, a multiply-free first stage, Q15 twiddles in flash (`tools/gen_twiddle.py`), digit-reversed input written directly by the windowing pass, and natural-order output. Stage 1 rounds ties to even, and twiddle products keep 6 fractional bits (5 in the radix-2 stage used for 2·4^k sizes), so the rounding bias stays at ~0.005–0.03 LSB per bin at the block-scaled input levels (up to ~0.1 LSB on tiny inputs, where twiddle-free butterflies still tie). It is overflow-free for any int16 input. Host test against a double DFT: 0.33 LSB rms error (esp-sdr's radix-2: 0.42). `FFTEVAL` against R4: floor bias +0.002 dB, 0.080 dB rms per bin (the old radix-2 kernel: −0.012 dB and 0.106 dB). `pio test -e native` (test/test_dsp) checks the kernel against a DFT, `metrics_db`, and the integer metrics on a synthetic tone. The kernel runs from IRAM (1 KB of RAM for 7 % of FFT time); the twiddles stay in flash, since moving them to DRAM saved only 60 µs for 3 KB.
- The S16 pass 1 uses one's-complement magnitudes, so one compare finds both ADC rails. Pass 2 is specialised per output order and conjugation.
- **DSP region:** the dump only writes the upper half of the reserved bank (0x40830000). Its lower half (0x40820000, 64 KiB) is reserved only because the modem owns the whole bank during a capture, and its contents survive captures (checked: 4000+ captures of every size and rate, `RECALMODE EVERY`, hardware AGC). `radio_dsp_region()` exposes it. On the C5 it holds the R4 table (16 KiB, previously heap for life), the float work buffer, the R2 table and `FFTEVAL`'s buffers. This is what made R2 loadable and `FFTEVAL` work on the C5.
- `FFTEVAL` crashed on the C5 (R2 couldn't load, and the eval used the result anyway). Now psd errors are reported per type (`FFTEVAL SYNTH R2 ERR …`), types load one at a time, failed esp-dsp inits are rolled back (they leaked their twiddle table), and the float reference is R4 for power-of-4 sizes.
- Timings above 65.5 ms (R2/R4 on the C5) no longer saturate: all µs fields in the metrics and telemetry frames are u32 (metrics header 34 bytes, telemetry 62). The device→UI stream makes no promise of compatibility with older firmware or recordings.
- Then (S16R, all 8 channels, pair mode): hop ≈ 6.6 ms = tune 1.1–1.3 + capture 1.9 + DSP 3.6 (prep 0.8, FFT 2.0, power 0.3, metrics 0.4–0.5, spectrum 0.3 every 4th hop). R2/R4: ~68 ms/hop (FFT 50 ms in soft float). S16: 8.1 ms/hop.

**Capture latency on the C5 (2026-10-08): 1.79 → 0.13 ms per capture; hop 6.6 → 4.7 ms, 36 → 52 rotations/s.**
- `adctrig` (librftest `mac_common.o`) disassembled: for selector 0 it sets the length, rate and lane selectors (0x600a9004/08/18), takes the SRAM bank (0x60095004), selects raw source 15, pulses the trigger (0x600a9004 bit 19) and busy-waits for done (bit 18). Its closing `phy_printf` is compiled out at log level NONE.
- Timing the unrolled sequence: trigger to done is 52 µs for 4096 samples (the dump itself). The other 1.65 ms was one read-modify-write: `0x600a20b4 &= ~1`. Each access to that register stalls the bus ~840 µs and reads 0, so it sits in a block that isn't clocked here (adctrig only treats it specially for its BLE selector).
- `radio_capture` now drives the dump registers directly and leaves 0x600a20b4 alone. Averaged per-LO spectra match `adctrig` within run-to-run variation (alternated three times), all six rate codes give complete captures, and there were no capture errors.
- Hop now (S16R, 8 channels, pair mode, spectrum every 4th hop): ≈ 4.7 ms = tune 1.0–1.1 + capture 0.13 + DSP 3.5. Tune (`phy_set_chanfreq`) and DSP are what remain against the 2.5 ms target.

**Calibration on the C5 (2026-10-08): `RECALMODE CACHE`, the new default.**
- `ONCE` (calibrate at 5787 MHz, then only tune) vs `EVERY` (calibrate at each LO, ~41 ms), raw I/Q at 12 LOs, gain 60, dummy load:
  - DC offset grows with distance from 5787 MHz under `ONCE`: ~5 counts at 5798, 19–25 at 5751–5835, 39–58 at 5724/5687/5872–5909, 73 at 5650 (noise rms ~5–6 counts, 10-bit ADC). Under `EVERY` it stays ≤ 10 counts everywhere.
  - Noise floor away from DC: the same in both modes.
  - Bursts of raised floor (gain 40, single mode): under `ONCE`, some calibrations leave one or two LOs with the whole capture raised 10–30 dB (filter-shaped, steady over the 920 µs capture, lasting a few tens of ms) in ~50–60 % of their frames; which LOs depends on the calibration (~5 of the first 20 calibrations of a session, then none in the next 30). Separately, 1–5 % of frames at 5724 and 5872 MHz after every calibration. `EVERY`: 4 events in 8596 frames. Settle time (100 µs to 20 ms) made no consistent difference. External bursts would not depend on the calibration mode, so these come from the receiver; the exact mechanism (likely the gain state) is not pinned down.
- What a 5 GHz calibration changes in `phy_param` (diffed across calibrations): the RX IQ correction (+222, 14 bytes) and the two DC tables (+384, 272 bytes; +912, 56 bytes). `phy_set_rx_gain_table` rebuilds the RX gain memory from the DC tables in ~160 µs. A few other bytes (+288, +714, +1024) change too but are not needed.
- `RECALMODE CACHE` (`recal_c5.c`): the first visit to an LO calibrates and saves those three areas (16 LRU slots × 342 bytes, 5.5 KB static, so ~24 KB heap free while scanning); later visits restore them and rebuild the gain table. `RECAL` clears the cache. 2.4 GHz on the C5 has other areas and falls back to calibrating every LO; the S3 keeps `ONCE` as its default.
- Results: DC offset ≤ 9 counts at every LO on restore-only passes, the same as `EVERY`; no stuck LOs over 20 fresh calibrations; the remaining ≤ 1 % events are at 5724/5761, whose windows include the 5736–5752 MHz bump seen with the dummy load (probably real RF; it matches a 20 MHz Wi-Fi channel 149). Cost: tune 1.04 → 1.22 ms, hop 4.73 → 4.92 ms (pair mode).
- Not covered: image rejection (needs a test signal). Temperature drift: see "PHY tracking on the C5" below.
- Rechecked 2026-10-10 (scanner metrics, 8 calibrations per mode, GROUP and SINGLE, run twice): hop time the same (4263 vs 4270 µs); under `ONCE` R1/R2/R7/R8 have RSSI sd 0.9–3.5 dB with 1.5–7 % of frames > 3 dB over the median (99th percentile +7.5–9 dB, below the 6 dB SIG threshold so no flags), vs 0.3–0.45 dB and ≤ 0.2 % under `CACHE`. R3–R6 match. R3's ~1.5 dB sd in both modes is Wi-Fi channel 149.

**PHY tracking on the C5 (2026-10-10, after esp-sdr 5ede49b/77ffc12).**
- `CONFIG_ESP_PHY_PLL_TRACK_PERIOD_MS=1000`: an esp_timer callback runs `phy_param_track_tot` every second under the PHY lock (~50 µs). Its `phy_cal_param_track` compares the temperature (`phy_param` +0) with the one at the last calibration (+1024); from a difference of 30 (or `phy_param[1068]` when bit 1 of [1067] is set) it redoes the RX calibration at its reference channels (~45 ms): 2.4 GHz DC, gain table at 2432 MHz, 5 GHz DC (+384/+912) and IQ at 5520 MHz (+222), the areas `CACHE` saves. Idle at room temperature the readings were 51–55 against 52, so it had not fired.
- Forced every second (threshold 0): our calibration interleaved with it hung the scanner task (commands still answered) after 2.4 s in `EVERY`, and after ~20 s in a run with repeated `RECAL`. With a single LO (one channel enabled), its reference-channel tables stayed in place: DC −44 → −28 dB, RSSI sd 0.3 → 4–7 dB in `CACHE` and `ONCE`. With four LOs `CACHE` restored them on the next hop.
- Now `radio_tune` runs under `phy_get_lock()`, and a `--wrap` of `phy_set_rx_gain_cal_dc` counts DC measurements outside `c5_recalibrate`; after one, the next tune clears the cache and recalibrates. Forced every second: no hang in 3 min (2471 `EVERY` calibrations against 120 tracker runs), single-LO RSSI sd 0.3–0.5 dB. This also refreshes the cache after a 30-unit temperature change. A tracker run during a capture can still spoil that capture (as in esp-sdr, the lock is not held across acquisition).
- The S3 has the same tracker and no lock yet.

**RotorHazard mode (2026-10-10).** The board is a RotorHazard timer node: one
serial multi-node processor with 8 seats (node API 36), so a stock RotorHazard
server drives it with only `SERIAL_PORTS` configured.
- Boot is silent in RotorHazard mode; `PROTOCOL MONITOR` switches to our
  protocol, and in monitor mode a lone 0x22 after ≥100 ms of input silence (and
  nothing for 5 ms after it) switches back and answers it. Our command lines in
  RotorHazard mode start with `A`–`P`, which RotorHazard does not use.
- Seats feed `lap.c` (255 ms running median, EnterAt/ExitAt crossing, pass at the middle
  of the highest plateau, peak/nadir history with 2-code hysteresis) from the
  `METRICS RSSI|SNR` byte codes of each hop. RotorHazard-mode defaults: `FFT
  128`, `CAPN 512`, `METRICS RSSI`, no spectrum.
- Verified with RotorHazard's own interface code (`tools/rh_check.py`, their
  main branch at 1e8bbb4): discovery in 2.0 s (count 8, API 36), seat
  frequencies (1111 = off) and thresholds set and read back, 0 comm errors in
  ~600–2000 reads, passes reach its pass callback with timestamps and peaks
  (with thresholds just above the noise). Taking over a board left streaming in
  monitor mode worked first time, without retries. R1–R6 (3 LOs): ~3.5 ms
  between updates of a seat, ~285 /s.
- **Level filter, 2026-10-11:** our levels jumped around more than a
  RotorHazard node's. Their node firmware (Arduino and S32_BPill alike,
  `RssiNode.h` `FILTER_MEDIAN`) takes a running median of 255 single ADC
  reads at ~1 kHz per node, so ~255 ms, reported with the middle sample's
  time; their server does no filtering. Our median of 3 covered ~10 ms.
  `lap.c` now keeps a running median over 255 ms (at most 255 updates):
  a ring of level codes, a 256-bin histogram (one byte per bin), and one
  timestamp per 8 updates, interpolated; ~950 B per seat. It reports
  nothing until the window first spans 255 ms or holds 255 updates.
  The 8 seats did not fit in the C5's static RAM below the RF dump bank
  (~5.1 KB left), so `rh_init` allocates them from the heap (`BOOT_CHECK`, before
  `scanner_init`): free heap while scanning 39.3 → 34.1 KB. On the C5 at
  manual gain 40 (RSSI, no VTX), each seat's node peak and nadir over 8 s
  stayed within 2–6 codes (1–3 dB). With `--enter 140 --exit 139`,
  `rh_check.py` saw 15 passes and 35 crossing changes in 30 s, with 0 comm
  errors.
- **Level codes in 0.25 dB, 2026-10-11:** with 0.5 dB codes (dBFS = code / 2
  − 127.5) codes 0–129 never occurred: the ADC noise in the ±5 MHz window is
  about one count per I/Q component at every gain up to ~40–50 (gain 0 is no
  quieter), −59 to −62 dBFS. Checked against raw I/Q: the board's RSSI codes
  match a numpy calculation on 16380-sample captures to within 0.5–1 dB at
  gains 0–83. RSSI and SNR codes are now 0.25 dB (dBFS = code / 4 − 63.75, SNR
  dB = code / 4), computed from the 1/256-code integer log before rounding, so
  this is real resolution. The noise floor reads ~13–21 (gain ≤ 50), ~65 at
  gain 60, ~150 at gain 83. The `LEVELS` per-bin floor stays a 0.5 dB
  spectrum code. Defaults EnterAt/ExitAt 190/180 became 125/105 (the same
  dBFS), peak/nadir hysteresis 2 → 4 codes (still 1 dB). The web UI's saved
  thresholds use a new storage key (old ones are dropped: they don't record
  their metric). With the 255 ms median, filtered noise at gain 60 moves 3–7
  codes (1–2 dB) per seat.
- The stray first-command `ERR command` seen with `widscan58cli.py` right after
  flashing came from the tty: after re-enumeration it starts with echo on, and
  whatever the device streamed in the instant before pyserial set raw mode was
  echoed back into the device's command line. With the silent boot there is
  nothing to echo (first command on a fresh tty answered normally).
- Web UI: a menu (Monitor / RotorHazard mode, dark mode) and a RotorHazard page
  that polls like the server (seat levels, EnterAt/ExitAt, level graph, passes
  with lap times). Through the bridge on the C5: 8 seats polled in a ~40 ms
  cycle, 0 failed reads in ~1000.
- Saved defaults (2026-10-11): `CONFIG SAVE` (RotorHazard mode only; it starts
  with `C` because `S` is a RotorHazard write command) keeps gain, FFT size,
  capture length, metric and LO plan in NVS (namespace `widscan58`, blob `rh`,
  versioned and range-checked on load). Boot and every `PROTOCOL RH` (or probe
  takeover) apply them; a metric change resets the seats' levels. Every
  `PROTOCOL MONITOR` applies `METRICS FULL`. The web UI no longer sends
  `METRICS` on entering RotorHazard mode; it reads the metric from `CONFIG?`.
  Checked on the C5: save, monitor round trip and reboot all bring back the
  saved values; an unsaved change is dropped on the next `PROTOCOL RH`.
- FFT size only (2026-10-13): in RotorHazard mode the capture is 4 × the FFT
  size, set by the firmware with `FFT` (`CAPN` answers `ERR rh_mode`), and the
  saved defaults no longer hold a capture length (blob version 2; a version 1
  blob is read without it). `FFT 64` (1.25 MHz bins, 256 samples) is allowed
  in both modes. Model of the ±5 MHz window: noise bandwidth 10.6 → 11.3 MHz
  from 128 to 64 points, a 10 MHz-wide signal 20 MHz away −88 → −72 dB, so
  still far below the image and ADC limits. Measured on the C5 (R1–R8,
  `GROUP`, `METRICS RSSI`): `FFT 128` 208 /s, `FFT 64` 240 /s (DSP 554 →
  367 µs). With 8 × 64 over 512 samples it was slower than 4 × 128 (184 /s:
  FFT −23 µs, prep +134 µs): each segment cost ~33 µs of soft-float setup.
- Per-segment setup in `psd_compute` (2026-10-13): pass 1 now runs over all
  segments first and keeps integer sums per segment; the IQ moments update
  the per-LO state once per capture (weight 1 − (1 − 1/16)^segments, what
  the per-segment updates added up to) and `iq_coefficients` runs once; the
  S16 mean, shift bound and Q14 coefficients are integers. `FFTEVAL SYNTH`
  and `LIVE` match the float reference as before (S16R dmean 0.000 dB, drms
  0.08 / 0.04 dB). Prep and rate on the C5 (R1–R8, `GROUP`, `METRICS RSSI`):

  | Setup | Prep µs | Updates per channel |
  |---|---:|---:|
  | 4 × 128, 512 samples | 276 → 171 | 207 → 227 /s |
  | 4 × 64, 256 samples | 209 → 106 | 236 → 272 /s |
  | 8 × 64, 512 samples | 405 → 180 | 183 → 227 /s |
  | 4 × 1024 (`METRICS FULL`) | 1256 → 1106 | 50.9 → 51.1 /s |

  `IQCORR` now costs ~45 µs per hop at 4 × 128 (it was ~190 µs at 8 × 64).
  Levels with `IQCORR 1` vs `0` differed by up to 1.4 dB on R1/R2 right
  after a boot and 0–0.3 dB after a `RECAL`: the first-calibration problem
  in "Next steps" 8, not this change.
- Settle overlapped with the DSP (2026-10-13): `radio_tune` no longer takes
  or waits a settle time; it records when it moved the LO, and
  `radio_capture(…, settle_us, …)` waits until `now − tune end ≥ settle_us`
  before triggering. `do_hop` captures, then tunes the next
  hop's LO, then runs the DSP, so the settle passes during the DSP (a skipped
  tune, same LO, sets no wait). Checked first that a tune leaves the capture
  buffer alone while the DSP reads it: a checksum before and after the
  pre-tune changed in 0 of ~9000 hops, ~400 of them with a full
  recalibration (`RECALMODE EVERY`). C5, R1–R8, `GROUP`, `METRICS RSSI`:
  `FFT 64` hop 857 → 775 µs (272 → 296 /s), `FFT 128` 227 → 239 /s,
  `METRICS FULL` at 4 × 1024 51.1 → 51.5 /s. `SETTLE 2000` makes the capture
  wait ~1650 µs, so up to ~350 µs of settle is free at `FFT 64`. In
  RotorHazard mode (`rh_check.py`, 8 seats) 3.38–3.41 → 3.18–3.22 ms, a
  smaller gain (~50 µs per hop) than in monitor mode (~80 µs); not explained.
- PLL-only retune on the C5 (2026-10-13, `TUNESKIP 1`; the C5 default is now 3):
  between full tunes (every 2 s, and after a fresh calibration) a hop runs
  only the frequency-dependent parts of `phy_chip_set_chan` (`radio_c5.c`,
  `pll_retune`): `phy_rfpll_set_adc_rate` (ADC rate and RX filter mode; this
  is the 5830/5831 MHz switch above: without it R7 read ~1 dB high, with the
  filter of whichever LO had the last full tune), `phy_set_channel_rfpll_freq_new`
  (band, SDM, 5 GHz ckgen and PLL calibration; given the kHz correction at
  `phy_param+30` that channel setup passes, which `phy_chip_set_chan_ana`
  leaves at 0), the pbus memory (~14 µs) and the crystal duty (~13 µs), plus
  the RX gain table. Left out: AGC off/on, TX power and gain tables, DC
  memory clear, packet-detect DC cal, bandwidth registers.
  - The gain table (`phy_set_rx_gain_table`, ~170–200 µs) is most of what
    is left. It writes 84 entries through `phy_write_gain_mem` (~35 µs of
    it), now wrapped: the first build per LO is recorded and later visits
    replay it. A replay matched a fresh build bit for bit (0 differing
    entries in ~2600 comparisons, `ONCE` and `CACHE`). The table build also
    sets the AGC's maximum gain (`phy_param+292..294`,
    `phy_agc_max_gain_set`), which differs between LOs: replaying the
    entries alone read 2–5 dB high on R1/R2 with `RECALMODE ONCE`, so it is
    replayed too. Slots (8, ~6 KB heap) follow the calibration.
  - Keeping the tables fresh: at first each slot expired after 1 s and was
    rebuilt. All of a plan's tables were built together, so they expired in
    the same rotation: 4 rebuild tunes of ~420 µs once a second, a ~2.8 ms
    rotation (~355 /s) in RotorHazard mode's `loop_time`, which only reports
    the latest interval. Now the full tune records the table channel setup
    builds, and takes the plan's LOs in order, waiting at most a rotation
    for the next one, so each LO is refreshed once per cycle of full tunes.
    The scanner passes the plan's LOs with `radio_set_plan` (a first version
    inferred them from recently tuned LOs and picked the oldest table).
    Hop log (then at 200 ms): full tunes 5899, 5677, 5751, 5825, 5899, …
    ~202 ms apart, no rebuild tunes; the rotation with the full tune still
    took ~2.7 ms (~370 /s), 5 times a second.
  - Full tune interval 200 ms → 2 s. The 200 ms came with the S3 backend, a
    guess "in case the Wi-Fi driver touches the RX path", never measured.
    Test: 80 s in monitor mode (`METRICS SNR`, `FFT 64`, R1–R8 `GROUP`), a
    VTX carried around on R1: 10 s normal, 60 s with no periodic full tune
    (a temporary `TUNESKIP` bit; the 2 s table expiry still rebuilt the
    tables), 10 s normal. No full tune in the 60 s. The empty channels
    (R2–R8) held their RSSI and floor within ±0.2 dB in every 5 s window of
    all three phases (R7/R8 drifted −0.3 dB over the 80 s, in all phases
    alike), and the full tune forced at the end moved them by 0.00–0.12 dB
    (2 s before vs after). R1 read −21 to −50 dBFS as the VTX moved, peak
    SNR 35–46 dB in each phase. Now each LO's table is refreshed every
    LOs × 2 s (8 s for R1–R8 `GROUP`, 16 s for 8 LOs); the expiry backstop is
    (8 + 2) × 2 s = 20 s. Hop log: full tunes 2.0 s apart in plan order
    (5677, 5751, 5825, 5899), no rebuild tunes. Not covered: temperature
    changes over minutes, Wi-Fi driver activity.
  - Timing moves with the build by up to ~100 µs per hop with no change to
    the code involved (this last build: DSP 305 → 345 µs, 8 seats in
    RotorHazard mode ~2.2 → ~2.4 ms): code placement and flash cache misses.
    Fixed by running the scan loop from IRAM (next entry).
  - Tune (median, R1–R8, `GROUP`): 607 → 299 µs. Same build, R1–R8,
    `METRICS RSSI`: `FFT 64` 216 → 337 /s, `FFT 128` 182 → 261 /s; `METRICS
    FULL` (4 × 1024) 50 → 54 /s; `MODE SINGLE` at `FFT 64` 108 → 159 /s.
    `TUNESKIP 3` (also no RX path re-apply) saves ~35 µs more (376 /s), same
    levels; now the C5 default (RotorHazard mode, 8 seats: ~2.2 ms). The
    mask is reported as `tskip` in `STATUS?`/`CONFIG?`, and the UI's Scanner
    controls have a toggle per bit. `TUNESKIP 7` reads +27 dB: the PLL-only
    tune resets the manual gain too. Checked 2026-10-14 (gain 50): both kinds
    of tune clear the force bit (23) of 0x600a702c and keep the index (bits
    24–31), so `0x32c053e2` after `force_rx_gain` reads `0x324053e2` after
    every tune (~1000 PLL-only, 14 full). A write only when the force is gone
    (FPVGateC5MK be70d8c, against post-hop spikes from rewriting a force
    that still holds) would always write here; and our write comes before
    `SETTLE`, theirs right before a capture.
  - Levels vs the full tune (`CACHE`, dummy load, gain 50): channel RSSI and
    floor within 0.1–0.3 dB at `FFT 64`, 128 and 1024, per-bin floor within
    0.1 dB at every LO, DC within its run-to-run spread, same flags. Board
    spurs at 5680/5760/5920 MHz within ±0.4 kHz in `RAWIQ` captures, as with
    the full tune. `RECALMODE ONCE` scatters ±0.5 dB between runs either way.
  - RotorHazard mode (`rh_check.py`, `loop_time` median): 4 seats 1.6 → 1.22
    ms, 6 seats 2.4 → 1.81 ms, 8 seats 3.2 → 2.45 ms; 8 seats SNR 2.59 ms,
    `FFT 128` 3.22 ms, `FFT 256` 4.80 ms, `SINGLE` 4.89 ms. 2 minutes with 8
    seats: no comm errors, no resets.
  - The full-tune numbers move with the build: HEAD measured 473 µs tune,
    304 µs DSP and 284 /s at `FFT 64`; this build with `TUNESKIP 0` 607 µs
    and 404 µs with no change on that path. Both the PHY code and our DSP run
    from flash through the cache, and the DSP time also drops with the
    shorter tune (404 → 340 µs), so code placement decides some of it.
- Scan loop in IRAM on the C5 (2026-10-13). Hop times moved by up to ~10 %
  between builds with no change to the code involved: the scan loop ran from
  flash, and its cache misses depended on where the linker put everything.
  Now in IRAM: our hot path (`do_hop`, `psd_compute`, `metrics_level`,
  `metrics_floor_raw`, `lap_feed`/`rh_feed`, frame output, `tune_locked` with
  the PLL-only retune and gain table replay, `radio_capture`, the cal cache
  lookup; `IRAM_ATTR`), and through `src/radio/c5/hot_iram.lf` the libm
  helpers it calls (`lrintf`, `ceilf`, `floorf`, `sqrtf`, `ldexpf`, …; the
  soft-float routines are already in ROM) and the PLL-only retune's PHY
  functions (~4 KB, by section name: libphy is linked as `-lphy`, so ldgen
  cannot map its functions by symbol). `metrics_channel` and the rest of
  `METRICS FULL`, the spectrum and full channel setup stay in flash. Found
  with a call-graph walk over the linked ELF from `do_hop`.
  - Room: IRAM and static data share the SRAM below the RF dump bank
    (0x40800000–0x40820000), which had ~4.2 KB free for ~20 KB of code. Made
    by moving the cal cache (5.6 KB) and the gain tables (6.3 KB, from the
    heap) into the top 24 KB of the dump bank's lower half (the DSP keeps
    40 KB of it; it uses ~37 KB), `seg_stats` (768 B) into psd's region, the
    scanner state (4.2 KB) and the command reply buffer (3 KB) to the heap,
    and IDF's heap functions to flash (`CONFIG_HEAP_PLACE_FUNCTION_INTO_FLASH`,
    1.5 KB). IRAM 74.7 → 92.5 KB; 264 bytes are left below the bank. Free heap
    in monitor mode 24.9 → 19.9 KB (~1 KB more than the moves account for,
    not explained).
  - Test: a block of dead code (0, 1, 3, 7 KB) in flash moves everything
    linked after it. Per build, 3 s per mode, `FFT 64`, `METRICS RSSI`, R1–R8
    `GROUP`:

    | Pad | IRAM, `TUNESKIP 3` | Flash (previous commit), `TUNESKIP 3` |
    |---:|---|---|
    | 0 | 464.1 /s, tune 225 µs, DSP 255 µs | 329.5 /s, tune 298 µs, DSP 346 µs |
    | 1 KB | 464.4 /s, 225, 254 | 320.2 /s, 309, 378 |
    | 3 KB | 464.4 /s, 225, 254 | 308.2 /s, 314, 377 |
    | 7 KB | 464.1 /s, 225, 254 | 331.9 /s, 307, 349 |

    With `TUNESKIP 0` (full channel setup every hop, still from flash):
    318.0–318.2 /s vs 227–243 /s. Levels with both tunes within 0.16 dB.
  - Now: `METRICS FULL` (4 × 1024) 60 /s (hop 4.0 ms: tune 0.23, DSP 3.65);
    `METRICS RSSI` `FFT 128` 332 /s, `SNR` 318 /s. RotorHazard mode
    (`rh_check.py`): 8 seats 1.96 ms (~510 /s), 6 seats 1.52 ms, 4 seats
    0.98 ms; 8 seats SNR 2.0 ms, `FFT 128` 2.73 ms, `FFT 256` 4.29 ms,
    `SINGLE` 3.86 ms. No comm errors.
  - PlatformIO's builder runs ldgen into `.pio/build/esp32c5/sections.ld`
    and does not redo it when a `.lf` file changes; delete it after editing.
- Not yet tested with a VTX flying through a gate: EnterAt/ExitAt calibration
  for real passes, pass-time accuracy vs RotorHazard's RX5808 nodes, and RSSI vs
  SNR as the level.
- Gain and output filter (2026-10-16), after a RotorHazard developer's report:
  at the default gain 50 the levels pinned at 254 with a VTX within ~3 m
  (antenna on), while FPVGateC5MK 1.2.1 (gain 30) peaked at 2–3 m and did not
  clip at 0.3–1 m. Both measure the power in ~10 MHz around the channel from
  256 samples at 80 MS/s and map dBFS to nearly the same 0.25 dB code (theirs:
  dB in LSB², −10…53.75 onto 0…1023, ÷4 ≈ 4 × (dBFS + 64.2)), and both force
  the same PHY gain index, so the ~20 index steps (~15–20 dB, from our floor
  vs gain at 50–83) are the difference. At 50 the receiver's own noise already
  lifts the floor ~5 dB over the ADC's; at 30 the floor is the ADC's.
  - RotorHazard mode's built-in gain became manual 30 (monitor mode kept 50);
    since the gain sweep below, 45 in both.
    A saved gain still wins.
  - `LEVELFILTER MEDIAN|EMA`: the 255 ms median (default) or FPVGateC5MK's
    filter, a median of 3 and an EMA (their alpha 0.3 at ~1030 /s, τ = 2.72
    ms), with the weight 1 − exp(−dt/τ) from each update's interval (integer
    (2,2) Padé, within 1 % up to dt = 2τ) so τ holds at any rate. Saved with
    `CONFIG SAVE` (NVS blob v3; v1/v2 load as `MEDIAN`), in the web UI's
    Receiver card. The median costs little peak height at gate distances
    (±64 ms around the closest approach: ~0.4 dB at 3 m, 15 m/s), so the
    filter is a preference, not the fix; the gain is.
  - Not yet checked with a VTX: passes with each filter. (The gain → dB
    step: see the gain sweep below. The built-in gain is now 45.)

**Gain sweep (2026-10-16).** `GAIN MANUAL 0..83` (gain_max 83), 5 s per
index, in RotorHazard mode polled by RotorHazard's own interface code
(`RHInterface.update()` every 100 ms, as its server), 8 seats R1–R8, `FFT 64`,
`METRICS RSSI`, `MODE GROUP`, `LEVELFILTER MEDIAN`, `IQCORR 1`; first 0.5 s
after each change dropped. 25 mW VTX on R1, 0.9 m from the board (XIAO
ESP32-C5, no antenna fitted). Floor = median
of R2, R6, R7, R8. Run 1 (room occupied) and run 2 (another 25 mW VTX, room
empty); the numbers are run 2's, whose R1 held within ~1 dB per step (run 1's
wandered ±10 dB with people moving). Data and scripts: `tmp/gain-sweep/`,
`tmp/gain-sweep-2/` (not tracked).
- Gain per index, from R1's step-to-step change: 0.83 dB/index over 18–44,
  1.02 over 45–72, 0.98 over 25–72. Above ~25 the index is ~1 dB.
- Floor: ADC-limited, −60…−58 dBFS (codes ~13–24), from 10 to ~44, as a
  sawtooth: +0.3–0.6 dB per index, then a drop at 10 (−4.1 dB), 17 (−1.5),
  25 (−3.9), 30 (−1.0) and 38 (−1.5); at 6, 15 and 36 only some LO pairs
  drop. Identical in both runs, so it belongs to the gain table, not the
  signal. 0–9 is worse than 10–14 (floor 4 dB higher for the same signal).
  Above ~45 the receiver's noise dominates: +0.92 dB per index.
- The VTX is within 1.4 dB of the floor up to 13; 14: 2.5 dB, 17: 3.9 dB.
- Dead signal steps: 24 (+0.0 dB) and 30 (−0.25). Then 25 gives +1.5 dB
  with the floor −3.75 (margin +5.3 dB in one index), and 38 gives +1.5 with
  the floor −1.1. Reading: total gain keeps rising ~1 dB per index while
  gain moves between stages, and the floor falls where the later (noisier)
  stage gives some up. Not a bitfield in the index: the drops are not at
  multiples of 8 (8, 16, 24, 32, 40 are ordinary steps), are 7–15 apart, and
  move between LOs (the table is built per LO, `phy_set_rx_gain_table`).
  Not yet confirmed: dumping `gain_slots` (w0/w1/w2 per index) and diffing
  neighbouring entries would show which fields change at 10/17/25/30/38.
- R1 margin over the floor: 30: 12.9 dB, 38: 20.6, 45: 25.6, 50: 27.9; flat
  at 30.4–30.9 dB from 54 to 75 (floor and signal rise together), then
  falling (23.75 at 83).
- Clipping: R1's steps shrink from 76 (+0.4, +0.4, +0.25 dB) and it pins at
  254 from 78. R2, in the same 80 MHz capture, reads below the quiet seats
  from 74 (R1 at about −2 dBFS) and 6 dB below at 83, so the clip shows on
  the LO's partner channel a few dB before R1's code reaches 254. Run 1: the
  same from 76.
- Empty seats at high gain: R5, R6, R8 sit 1–2 dB above R2, R7, steadily
  (per-channel floor, not traffic). Wi-Fi ch 149 never showed: max − median
  ≤ ~1 dB per 5 s on every seat (the 255 ms median also removes bursts).
- Race captures at gain 30 (`tmp/rh-levels/`) peaked at codes 52–76; the
  bench at 30 read 68, so 0.9 m is about a real pass's level.
- Default gain 45 (both modes; the web UI's default too, was 50; monitor
  firmware was 50, RotorHazard mode 30). Races run 25 mW, and the timer
  stands at a gate corner: 1.52 m opening, passes at ~0.3–2.15 m, +9.5 to
  −7.6 dB vs 0.9 m. At 45: ~19 dB headroom at 0.3 m, ~18 dB margin at the far
  corner before antenna and median-filter losses. 48 would give ~2 dB more
  margin and ~3 dB less headroom; past ~54 gain buys no margin.
- Open: the RotorHazard developer's report (levels pinned at 254 at gain 50
  with a VTX within ~3 m, antenna on) is ~35 dB stronger than this bench
  (25 mW at 0.9 m, no antenna: code 151, −26 dBFS at 50). The missing
  antenna likely accounts for much of that, so with an antenna fitted 45's
  headroom is smaller than measured here. Repeat the sweep with the antenna
  on before relying on it. Done: 45 still holds with the antenna fitted
  (below).

**Gain sweep with the antenna on (2026-11-02).** The same question with an
antenna on the C5: 25 mW VTX (Betaflight MSP) 0.9 m away, stepped R1–R8;
per channel `GAIN MANUAL` 20–78 (steps of 4–5), ~0.4 s each, monitor mode
with lap timer settings (`MODE GROUP`, `FFT 64`, `METRICS SNR`, `SPEC 0`),
level codes as lap timer mode. Floor per channel = the hops with the VTX
two or more channels away. Then 400 mW on R1 and R6 at 40–54. Data and
scripts were in the session scratchpad (not kept).
- The antenna adds ~13 dB: R1 at 50 reads 202 (151 without).
- Weakest channel's margin over its floor, and R1's (strongest) level:
  40: 22 dB, 145; 45: 26 dB, 179 (19 dB below code 254); 50: 27.5 dB,
  202; 54: 28 dB, 218; 58: 29.5 dB, 235; R1 clips the ADC from 62. Margin
  is flat at ~30 dB from 58 up. From 45 up the floor (codes ~28–31 at 45,
  ~42 at 50, ~70 at 58) rises nearly as fast as the signal.
- Per channel: R1/R2 read ~10 dB above R6/R8 at every gain (VTX output or
  antenna response). The strongest channel sets the headroom, the weakest
  the margin.
- 400 mW (+12 dB): R1 rose 11.5 dB at 40, ~9 at 45 (214, no clipping),
  ~7 at 50 (229): the front end compresses before the ADC clips. R1 pins
  at 254 with ADC saturation at 54. R6 read 166 at 45.
- Wi-Fi (ch 149 area) shows only on R3/R4 (one LO): bursts in <1 % of
  hops, up to about the VTX's level at 0.9 m; from 45 up they clip the ADC
  on 0.2–0.7 % of that LO's hops. The empty floor's 99th percentile stays
  ~10 codes above its median, so the 255 ms median removes them;
  `LEVELFILTER EMA` (median of 3) is more exposed to a run of bursts.
- Keep 45. At the gate corner (+9.5 dB at 0.3 m, −7.6 dB at 2.15 m) that is
  ~9.5 dB headroom on the strongest channel and ~18 dB margin on the
  weakest, before median-filter losses. 40 trades ~4 dB of margin for
  ~8 dB more headroom (pilots at 200 mW and up passing close); above ~55
  a strong close pass clips.

**Power calibration (2026-10-18).** dBFS → dBm for the web UI's power meter
mode, with `tools/powercal.py`: a SmartAudio VTX set over Betaflight MSP,
VTX → u.FL pigtail → 30 dB pad → SMA adapter → (ImmersionRC RF Power Meter v2
| C5), three runs (meter, C5, meter), 8 channels × pit/25/100/400 mW, 8 s
steps; C5 at `MODE SINGLE`, `WIN 15000000 15000000`, gains 0–60 in steps of
3. Data: `tmp/powercal/` (not tracked).
- Meter over USB (CDC, CR LF, `OK` after each reply): `V`, `D` (average dBm),
  `E` (peak), `F<idx>` (7–15 = 5600–6000 MHz; the `F` query always answers
  35 on firmware 1.0.9, the set works). Its floor at 5.8 GHz: −24 dBm, so
  25 mW through 30 dB (R5–R8 about −20 to −22 dBm) is at its floor.
  It stayed on 380 s while polled (auto shutdown is 5 min).
- Betaflight drops pit mode sent with a frequency change, and a SmartAudio
  VTX still busy loses the next setting: resend until `MSP_VTX_CONFIG`
  reports it. The VTX's labels: 25 → 100 mW is ~3 dB, MAX ~32 dBm (1.6 W).
  Its output falls ~9 dB from R1 to R8 (repeatable back to back).
- The C5 is linear: the 100 → 400 mW step reads the same as on the meter
  within ~0.3 dB, and each step reads the same at every gain 0–24 (inputs
  −43 to −4 dBFS). At gain 0 the ±15 MHz window's noise is ~−55 dBFS
  (~−32 dBm at the input); −5.4 dBm read −30 dBFS, no compression. 400 mW
  on R1 clips from gain 33.
- Gain vs gain 0 (from the C5 alone, 400 or 100 mW): ~1 dB per index, but
  15 → 18 is +3.6 dB on R1 rising to +7.2 dB on R8; e.g. gain 12 is +10.4 to
  +10.9 dB, gain 24 +23.1 (R1) to +26.6 (R6).
- Offset at gain 0 (dBm at the C5's input − dBFS): R1 ~25.1, R2 24.6, R3
  24.2, R4 22.7, ±1.5 dB (the mean of two C5 connections, which differed by
  1–2.7 dB). R5–R8 not determined: their meter readings moved 2–6.6 dB
  between connections. Moving the cable chain by hand swung R7 at 400 mW
  between −9.2 and −22.9 dBm on the meter; the VTX's u.FL (before the pad,
  so it changes the VTX's load) is the likely cause. Repeat with the u.FL
  fixed in place and the SMAs tightened, swapping only at the far SMA.
- Check through the web UI's numbers, later the same day (C5 reconnected,
  30 dB, R1, gain 0): 25 / 100 / 400 mW read 15.3 / 17.0 / 22.8 dBm against
  the meter's earlier 15.2 / 17.8 / 24.0–24.4 (+0.1, −0.8, −1.2…−1.6 dB).
  The VTX's "100" and "400 mW" are really ~60 and ~250–280 mW. R2–R6 read
  within 1 dB of R1 at each level, where the meter showed the VTX falling up
  to 9 dB toward R8: those channels need the repeat above.
- One gain 12 setting in the C5 run clipped for all its 30 frames although
  the frames reported gain 12 (+~24 dB). 600 gain changes did not repeat it.

**Power calibration, repeat (2026-10-19).** The same setup with a new cable
and the chain fixed in place; the VTX's battery out between runs (it cools),
a fan on the VTX (in heat shrink). Data: `tmp/powercal/b_*`.
- The two meter runs agree within 0.5 dB on most steps (worst 1.65 dB, R8 at
  25 mW), against 2–6.6 dB in the first session. The meter reads 2–10 dB
  higher than then, the C5 ~2.5 dB lower at 400 mW: the two connections
  differed in at least one session, most likely the first.
- Offset at gain 0 (dBm − dBFS, mean of 25/100/400 mW): R1 27.9, R2 27.8,
  R3 27.3, R4 26.6, R5 26.4, R6 25.3, R7 25.2, R8 26.1; now in the web UI's
  `CALIBRATION`. Fit slope 0.81: the C5's steps between power levels read
  0.5–0.8 dB smaller than the meter's (the first session: within 0.3 dB), so
  the offset depends on the level by ~1 dB over 25–400 mW; not explained.
- VTX heating: a meter run from R8 to R1 read R8 as the forward runs did
  (+0.05 dB at 400 mW) and R1 0.8 dB lower than when R1 came first; the
  later channels lose up to ~0.8 dB over a 4.3 min run. The VTX's own fall
  from R1 to R8 at 400 mW is ~3.2 dB (both directions averaged). Meter and
  C5 runs share the schedule and start cool, so heating mostly cancels in
  the offsets.
- The chain (pigtail, "30 dB" attenuator, adapter, cable) loses only ~25 dB
  at R1: the meter straight on the VTX read 13.5 / 15.5 / 21.0 dBm at
  25 / 100 / 400 mW (22 / 35 / 124 mW), 25.0 / 24.8 / 24.5 dB over its
  readings through the chain, with the same steps between levels, so not
  the meter's low end. The web UI on that chain with 30 dB entered read
  ~45 mW; with 25 dB it would be ~14 mW, ~2 dB under the meter (C5
  connection or VTX temperature, as in the first session). The warning
  dialog now calls the reading relative to the user's setup.

**Does the C5 transmit? (2026-10-19).** A C5 near the RF power meter moved
its readings, so the meter (ImmersionRC v2, average `D`, peak `E`) went
straight on the C5's RF port, polled for 4–5 s per state. Its floor is
−24.5 to −23.6 dBm average across 5650–6000 MHz (the meter's correction
per frequency; spec starts at −20 dBm), peak ~0.6 dB above that; `E` does
not hold a peak for long, so a short burst only shows if a poll lands on it.
- Idle, scan stopped, scanning in `RECALMODE CACHE`: at the floor.
- `RECALMODE EVERY`, one channel (`MODE SINGLE`) at each meter point
  5650–5900: the same as `CACHE` within 0.2 dB, on every channel. The
  per-hop calibration in `EVERY` no longer redoes the loopback IQ
  calibration (esp-sdr 77ffc12, below), which fits.
- `RECAL` (cache cleared, each LO's full calibration once): peak −22.1 to
  −22.3 dBm, ~1.7 dB over the floor, average unchanged: a small burst, likely
  the loopback IQ tone, seen twice; missed once by a check that started 1 s
  later.
- Boot (`REBOOT`): average up to −4 dBm, peak +6.3 dBm (~4 mW): the
  power-on calibration. Any reset sends it again, including a port open
  that resets the C5 (a RotorHazard server's).
So while scanning the C5 sends nothing the meter can see (< ~−22 dBm peak
at its port). It does transmit at boot (strongly) and after `RECAL`
(weakly): during a power calibration, don't reset the C5 or clear its
cache while the meter is measuring nearby. The test scripts were not kept;
they set the C5 state over its port and polled `D`/`E` alternately.

**Level jumps behind a powered VTX (2026-10-19).** Power meter mode
sometimes showed ~4 W for about the smoothing time with a 25 mW VTX behind
the ~25 dB chain. Power meter mode's scan (8 channels, `MODE SINGLE`, gain
0, ±15 MHz window), counting captures more than 6 dB over a channel's
running level:
- Single captures, on the VTX's channel and on empty ones, +15 to +42 dB
  (empty channels up to −12 dBFS, about +13 dBm at the input at gain 0: no
  real signal here), often with 1000–4096 of 4096 samples clipped, some
  without signal in the window (all samples on a rail).
- 7–96 per 90 s with the VTX on or in pit mode, varying from run to run
  rather than with the VTX's mode; none with the VTX unpowered (2 min and
  10 s) or nothing connected (2 min). The calibration runs' two clipped
  30-frame sets (gain 12 on 2026-10-18, gain 3 here) were likely the same.
- Not PHY tracking: a test build counted its runs (a `--wrap` of
  `phy_param_track_tot`, once a second) and flagged the frames after one:
  no jump in ~200 followed one, none ran during a capture, and holding the
  PHY lock across the capture did not stop them.
- No register change: `REGWATCH` (three modem register blocks around each
  capture) showed nothing at 11 of 15 jumps, including +36 dB clipped ones;
  at the other 4 only 0x600a704c, already before the capture and back by
  the next, its three bytes up ~31 for +36 dB and ~15 for +18 dB: it
  behaves like a power measurement, so the receiver saw the energy. Other
  changes, unrelated to the jumps: 0x600a706c on every LO within ~40 ms
  every few seconds; 0x600a708c and 0x600a7138 step together every ~10 s.
- So energy reaching the input, not our gain or math; most likely conducted
  from the battery-powered FC and VTX (shield, ground), not yet isolated:
  next, the VTX powered with the coax off the C5, and the C5 on an isolated
  USB port or behind a DC block. The web UI's averaging now leaves clipped
  captures out (OVER only when most of the window clipped); unclipped jumps
  still count.

**Antenna SWR with an RF bridge: does not work (2026-10-19).** The idea: a
user checks an antenna in the field (a broken element, or antenna A vs B)
with the quad's VTX as the source, a cheap return-loss bridge and the C5
reading the reflected level against an Open reference (scalar only: the
C5 has no coherent reference for phase). Comparing antennas needs ~30 dB
of directivity at 5.8 GHz (with 20 dB, a true 15 dB return loss reads
anywhere from 7.8 to 18.9 dB). Tested with a common "0.1–3000 MHz"
resistive bridge (ports RF IN / REF / DUT / OUT, 50 Ω on REF): the VTX at
400 mW over MSP through the ~25 dB chain into RF IN, OUT on the C5,
`tools/powercal.py c5` at gains 0–60 on 10 channels from 5645 to 5945 MHz,
each DUT state against Open at the gains where both read cleanly.
- Open: about −35 dBm at the C5, ~32 dB below RF IN (~12 dB expected for
  this kind of bridge in its rated range); up to ~38 dB over the window
  noise (gains 48–51). Two Open runs agreed within ~1.5 dB.
- 50 Ω on DUT: **3–8 dB above Open** on every channel (+2.9 at 5658, +8.1
  at 5806 MHz), where a working bridge reads 20–30 dB below. At 5.8 GHz the
  output is stray coupling, not the reflection: no usable directivity,
  not even go/no-go. The antennas were not measured.
So not with this bridge. A coupler or bridge rated for 5.8 GHz, plus a
25 mW VTX (~$25 now) and pads, costs about as much as a cheap 6 GHz VNA,
which also measures properly. Other sources considered: a second C5
(`esp_phy_wifi_tx_tone` is in the C5's `librftest.a`, documented for
channels 1–14 only) and a broadband noise source (whole band at once, but
users don't have one).

**Image rejection vs IQ calibration on the C5 (2026-10-10).** esp-sdr 77ffc12 stops redoing the (transmitting) loopback IQ calibration on retune and keeps the startup IQ. Tested with an analog VTX at low power on R7 and R1, antenna on the C5, gain 66, `RECALMODE EVERY`; LO stepped so the VTX sat at ±4…±36 MHz, 8 × 9180-sample captures per point, image rejection = VTX power in ±4 MHz around its offset vs the mirrored band (floor subtracted). The VTX was only ~23–28 dB over the floor in that band, so values above ~30 dB are floor-limited.
- Per-LO IQ (current): R7 27–34 dB, R1 24–33 dB.
- Startup IQ only (esp-sdr): ~20 dB at every offset at both channels (R7 18–21, R1 20–22). The startup words (+222: `f5 04 f4 04 f0 07 f0 06 ee 09 ec 0d e9 11`) are far from the per-LO ones at 5.6–5.9 GHz (`00 12 … 01 12`), which barely change across the band. In pair mode R7's image lands 1 MHz from R8 (and R1's from R2), so this would put a ~−20 dBc ghost on the partner channel.
- IQ zeroed: about as good as per-LO at R7 (not tried at R1).
- IQ measured once at 5795 MHz, then DC-only per LO: R7 28–35 dB, R1 25–31 dB, the same as per-LO within the measurement. The −20 MHz point at R7 (22 dB in every mode) has the 5920 MHz board spur in its mirror band.
- Pair-mode ghost (VTX close on R1, gain 50, R1 at about −8 dBFS): in GROUP R2 read ~20 dB below R1 (SNR 14, SIG 99 %); in SINGLE R2 was at the floor. It is R1's image (−19 → +19 MHz, inside R2's ±5 MHz window). Image rejection vs offset at fresh LOs was 40–50 dB, but 20.7 dB at the cached LO 5677. In 4 of 8 reboots the first calibration of 5677 had ~20 dB; `RECAL` gave 30–32 dB in every case (10 fresh calibrations at 5677: 37–40 dB by the raw-capture measure). Even then R2 stays ~13 dB over its floor with a VTX this strong. A moment-based digital IQ correction (E[I²], E[Q²], E[IQ] per capture) applied offline gave 55–58 dB at the same captures, the bad-calibration one included.
- Now in the DSP (`IQCORR`, default on; `psd_iq_t`): pass 1 also sums I², Q², I·Q per segment; the centered moments are averaged per plan hop (weight 1/16 per segment, reset on config change and `RECAL`), and pass 2 rebuilds Q as c1·Q + c2·I (Q14; 1, 0 is bit-exact with it off). Estimates beyond a 0.7–1.4 gain ratio or |ρ| > 0.3 are ignored. A Python model of the integer path on the bad-calibration captures: 20.7 → 49–55 dB from the first capture (that calibration's error was mostly gain, Q ≈ 1.2 × I). Cost on the C5: DSP 3.72 → 3.90 ms per hop, hop 4.54 → 4.71 ms. No signal: floors, RSSI and its sd unchanged on all channels.
- With the VTX on R1 (SNR 35–40 dB), GROUP, a bad first calibration after boot: R2 SNR 15.5–18.5 dB, SIG 100 % with it off; −0.7 dB, SIG 0 % with it on (toggled twice). With a good calibration: 0.5–2.2 dB off, −0.6 dB on. SINGLE (R2 on its own LO): −0.2 dB either way. `RAWIQ` stays uncorrected. Why the first calibration after boot is bad about half the time is still open.

**Analog filter and R8 on the C5 (2026-10-08).**
- The noise floor (dummy load) is flat to ±37 MHz at LOs up to 5830 MHz, but from 5831 MHz up it follows the filter skirt: −2.5 dB at ±22–28 MHz and −9.5 dB at ±34–40 MHz relative to the center, with the center level unchanged. The switch sits exactly between LO 5830 and 5831 MHz and is repeatable; recalibrating (`RECALMODE EVERY`) does not change it, and `FILTER 60` moves the skirt inward. So it is a PHY setting that changes with frequency (most likely inside `phy_set_chanfreq`; 5830 MHz is Wi-Fi channel 166, near the top of UNII-3), not RF roll-off. In Raceband it only affects the R7/R8 LO. (It is the ADC rate and a digital decimation filter: see "The 5830/5831 MHz skirt is the ADC rate and a digital filter", 2026-10-21.)
- Filter response, measured with board spurs as test tones (the LO stepped in 2 MHz steps so a spur crosses the baseband; spur peak level in 9.8 kHz bins, 3 captures per point; the 0 MHz point is lost to DC removal):
  - Above 5831 MHz (5920 MHz spur, clean): code 0 is −3 dB at ±23 MHz, −6 dB at ±26, −10 dB at ±29.5, −20 dB at ±34; code 20 is −3 dB at ±17.5, −6 dB at ±19.5.
  - Below 5831 MHz (5760 MHz spur; the spur level scatters ±3 dB from LO to LO, so only coarse edges): −6 dB below the passband plateau at about ±32 MHz for code 0, ±20 for code 20, ±14 for code 40 and ±12 for code 63. Code 0 looks somewhat wider here than above 5831, consistent with the flat floor.
  - The profile's `passband_hz` of ±24 MHz matches code 0 above 5831 MHz and is conservative below.
- R8: LOs up to 5958 MHz tune and capture normally, and the spurs appear at their expected offsets (within ±30 kHz) at every LO, so tuning above esp-sdr's validated 5895 MHz works. From the pair LO 5899, R8 (+18 MHz) sits ~1.7 dB down the code-0 skirt and its ±5 MHz RSSI window spans −1 to −2 dB; R7 (−19 MHz) is about −1.3 dB. R8 is usable; a response EQ (`CALFLAT`, §4.5) would remove the tilt. The 5920 MHz board spur is 3 MHz from R8, inside its RSSI window (masked, see below).

**The 5830/5831 MHz skirt is the ADC rate and a digital filter, not the analog filter (2026-10-21).**
- Register diff after a full channel setup (`TUNESKIP 0`) at 5829–5832 MHz, all analog I2C blocks (0x61–0x6e, 0x78, 0x80) and the modem blocks 0x600a0000/0400/0800/7000: the analog filter code (0x67 regs 6/7) and every other analog register are the same on both sides. Three settings change, repeatably, all written by `phy_rfpll_set_adc_rate`:
  - ADC rate, `phy_adc_rate_set`: I2C 0x66 reg 4 bit 2 (1 at rate 0) and 0x600a0448 bits 1:0;
  - RX filter mode, `phy_rx_filter_mode`: 0x600a0430 bits 21:18.
- `phy_rfpll_set_adc_rate` (libphy, linked into IRAM): in 5 GHz, ADC rate 0 and filter mode 0 (mode 4 at 20 MHz bandwidth); above 5830 MHz, rate 1 and mode 8. In 2.4 GHz at 40 MHz bandwidth, rate 1 and mode 8. It is called from `phy_chip_set_chan` in the same object, so `--wrap` cannot reach it.
- Filter mode values: 0 is the widest; 4 and 12 give a ~20 MHz filter (−13 dB at ±18–22 MHz, −16 dB beyond); 1–3, 6 and 15 zero the output. Mode 8 only narrows at ADC rate 1: forced at LO 5800 (rate 0), it changes nothing. So mode 8 looks like the decimation filter behind a faster ADC.
- Comparison of five settings, forced after every tune (full or PLL-only; debug `ADCMODE <rate|-1> <mode|-1>`). Gain 45, scan stopped, `RAWIQ` 16380 samples at 80 MS/s. Shape: the noise floor relative to ±1–6 MHz. Tones: the 5760 and 5920 MHz board spurs (4096-point FFT, level over the floor ±0.5–2 MHz from the tone); the 5760 spur scatters ±1–2 dB between runs. "Aliases": the 5760 and 5920 spurs 50–60 MHz from the LO, looked for at offset − 80 MHz (an in-band tone is ~68–71 dB). These turned out not to be aliases: see the comb item below.

  | Setting | Floor at ±34–38 MHz | Tone over floor, LO 5899 (+21 MHz) | Tone over floor, LO 5780 (−20 MHz) | Line at −20 / −30 MHz, LO 5700 / 5710 | Line at −20 MHz, LO 5860 |
  |---|---|---|---|---|---|
  | Stock | −2 to −3.5 dB ≤ 5830, −11.5 above | 20.1 dB (tone 70.5) | 15.8–18.2 | 62.7 / 58.2 dB (13.9 / 10.9 over the floor) | not seen |
  | A: mode 0 | −2 to −3.2 everywhere | 18.4 (tone 71.2) | 17.1–18.0 | 64.2 / 57.0 | not seen |
  | B: rate 1, mode 0 | −1.5 to −2.5 everywhere | 18.3 | 13.5–16.7 | 54.1 / 51.3 (3.4 / 2.7 over) | not seen |
  | C: rate 1, mode 8 | −10.5 to −12 everywhere | 20.0 | 17.1–17.7 | 53.0 / 45.5 (4.8 / 3.0 over) | not seen |
  | D: rate 0, mode 0 | −2.5 to −3.2 everywhere | 12.1 (tone 63.5) | 16.7–18.7 | 64.9 / 56.7 | 64.6 (14.9 over) |

  The floor's level (±1–6 MHz) rises ~1 dB with mode 0 at rate 1 (A above 5830, B everywhere): noise from beyond ±40 MHz folds in once the decimation filter is open.
- What it means:
  - The skirt is digital and after the ADC, so it attenuates signal and noise alike: it never cost R7/R8 any SNR, only ~1.3 dB of reported level at ±21 MHz (the R8 tilt in "Analog filter and R8" above).
  - A gives R7/R8 the same response as the other LOs (flat to −2.5 dB at ±38 MHz), for ~1.7 dB of SNR there.
  - The odd multiples of 80 MHz in the board's spur comb (5680, 5840 MHz) only exist at ADC rate 0: at rate 1 they are gone (14–16 dB over the floor → not seen, from LOs 5690 and 5830), while the multiples of 160 MHz (5760, 5920) stay. So the comb comes from the ADC clock (presumably 80 MHz at rate 0, 160 MHz at rate 1). A comb tone's alias always lands where the comb line 80 MHz away sits, so the "alias" column above is the 5680 and 5840 lines received directly, not alias rejection. Alias rejection measured with a VTX: below.
  - C (the above-5830 setup everywhere) keeps stock SNR, removes the 5600/5680/5840 MHz board spurs (5840 is in R6's RSSI window), and gives every LO the same shape. Its cost is the skirt on every LO: measured with a VTX (below), pair-mode channels read 0–0.75 dB lower than stock, and ~0.8 dB lower than the same channel at +8 MHz; a per-bin EQ (`CALFLAT`, §4.5) would remove that. The power calibration ("Power calibration" above) was made with stock settings.
  - D (rate 0 above 5830) loses ~7 dB of tone, presumably why the PHY switches there.
- Changing the rate only around the capture (debug `I2COVR`/`REGOVR`) is not a valid test: rate 0 at 5899 lost 8 dB of tone and rate 1 + mode 8 at 5780 lost 4–6 dB. Set right after the tune, as above, the levels hold. The filter mode alone can be switched around the capture.
- Analog filter codes at rate 0 (`FILTER`, 0x67 regs 6/7; the PHY's own setting is 16/18 at every LO and ADC mode, `c5-race` overrides it with 0). The 5760 spur at ±10/±20/±30 MHz, relative to ±10 MHz (~68.5 dB): code 0 −1.8 / −7 dB at ±20 / ±30; 10: −1.2 / −15; 16/18 (PHY): −4 / −18; 20: −8 / below the floor; 30: −11; 40: −16.5. Codes above ~10 cut the pair-mode channels at ±18–19 MHz. No code changes the ADC rate or the filter mode (`phy_rfpll_set_adc_rate` only looks at band, bandwidth mode and frequency).
- Alias rejection with a VTX on R1 (5658 MHz; through the attenuator, 34 dB over the floor in a ±5 MHz window, peaks ~35 of 511 counts). The LO stepped so the VTX sits 50–70 MHz either side; band power in ±5 MHz at the alias (offset ∓ 80 MHz, comb lines and DC masked) against the VTX's direct level at ±10 MHz (~103.5 dB). Two passes each, within 0.5 dB:

  | VTX offset (alias at) | Stock, code 0 | B: rate 1, mode 0 | Stock, code 10 | C: rate 1, mode 8 |
  |---|---|---|---|---|
  | ±50 (∓30) | 24 dB down (7.5 dB over the floor) | 24 (6 over) | ~34 (1.5 over) | not seen |
  | ±55 (∓25) | 27.5 (5 over) | 26.5 (4 over) | at the floor | not seen |
  | ±60 (∓20) | 30.5 (3 over) | 30 (2.5 over) | at the floor | not seen |
  | ±65 / ±70 (∓15 / ∓10) | ~31–33 (2–3 over) | the same | the same | the same (4 over) |

  - At rate 0 the analog filter is the only anti-alias filter: a narrower code helps (code 10: ~10 dB) at the cost of the ±30 MHz passband. Rate 1 alone (B) does nothing; mode 8 is the anti-alias filter, and in C the aliases from 50–60 MHz are below the noise (C's window there is ~68–72 dB, all of it noise; ≥ 12 dB better than stock).
  - The residue at ±65/±70 MHz is the same in every setting, C included, so it is not aliasing: something at the VTX's frequency ± 80 MHz (a VTX spur, or a receiver product). Not pinned down.
  - In Raceband this is the open alias question (§7): from LO 5677 (R1/R2), R3 (5732, +55 MHz) aliases to −25 MHz, in R1's window; from LO 5750 (R3/R4), R2 (−55) lands at +25 (R4's window) and R5 (+56) at −24 (R3's). Stock passes those ~27 dB down; C does not show them.
  - One C capture (VTX at −60) had a burst (peak 113 counts, +25 dB over the floor), not repeated; left out.
- Levels on R1–R8 with a VTX at 25 mW (Betaflight MSP sets the channel, `powercal.py`'s `Msp`), through the attenuator; monitor defaults (`CHANNELS DEFAULT`, gain 45, code 0, `METRICS FULL`), RSSI median of 60 frames, stock and C alternating, two passes. GROUP puts the channel at −19 / +18 MHz from its LO, SINGLE at +8 MHz.

  | | R1 | R2 | R3 | R4 | R5 | R6 | R7 | R8 |
  |---|---|---|---|---|---|---|---|---|
  | GROUP, stock (dBFS) | −26.2 | −38.9 | −28.4 | −46.9 | −38.3 | −33.7 | −34.7 | −37.1 |
  | GROUP, C − stock (dB) | −0.75 | −0.31 | +0.09 | −0.01 | −0.42 | +0.11 | +0.01 | −0.11 |
  | SINGLE, C − stock | +0.31 | +0.40 | +1.18 | +0.80 | +0.68 | +0.20 | 0.00 | −0.02 |
  | C, GROUP − SINGLE | −0.97 | −0.73 | +0.80 | −1.99 | −0.75 | −0.23 | −0.99 | −0.79 |

  - R7 and R8 already run C's setup and read the same either way (the control). Below 5830, C reads ~0.5 dB higher at +8 MHz (rate 1 has a little more gain) and its skirt takes ~0.8–1 dB at ±18–19 MHz, so in GROUP C reads 0 to 0.75 dB lower than stock. Every channel now has the R7/R8 tilt: ~0.8 dB between ±18–19 MHz and +8 MHz.
  - R3 and R4 differ by 1–2 dB between passes (Wi-Fi channel 149 overlaps them); the others within ~0.5 dB. Isolated outlier captures (up to 38 dB, a few with clipping) in both settings, mostly right after a switch; the medians are unaffected. The levels differ by channel because of the VTX and the path, not the receiver.
  - The power calibration's ±1 dB holds for C in GROUP except R1 (−0.75) at its edge; it was made in SINGLE (power meter mode), where C reads up to ~1.2 dB higher, so it wants redoing under C. The measurements used a debug build (`I2CRD`, `PEEK`, `I2COVR`/`REGOVR`/`OVR CLEAR`, `ADCMODE`), not kept.
- **C is now the default** (`adc_path_set`, `radio_c5.c`): `phy_adc_rate_set(1)` and `phy_rx_filter_mode(8)` after every tune (full, PLL-only, and the wake-up from `PHYIDLE`) at LOs up to 5830 MHz; above it the PHY already does so. Checked on the board: the same noise shape at 5677/5750/5800/5899 MHz (−11 to −12 dB at ±34–38), hop 4.04 ms and tune 237 µs as before (~60 rotations/s, R1–R8 `GROUP`), 5680 and 5840 MHz gone (2 dB over the floor from LOs 5690 and 5830) while 5600, 5712, 5760 and 5920 stay; the spur mask (`c5_spurs_khz`) and the simulator's list dropped 5680 and 5840. Not checked: the lower sample rates (`RATE 1`–`5`) at ADC rate 1. The power meter's `CALIBRATION` was made at rate 0. In power meter mode (`SINGLE`) R6–R8 already ran rate 1 (R6's LO is 5835 MHz), and the 2026-10-19 offsets step down ~1 dB from R5 to R6, the same way; R1–R5's offsets are lowered 0.5 dB for it (from the SINGLE row above, +0.3 to +1.2 dB at gain 45), an estimate until the calibration is redone.

**Tune time on the C5 (2026-10-08): 1.22 → 0.68 ms per hop; hop 4.93 → 4.38 ms, 51 → 56 rotations/s (pair mode, `RECALMODE CACHE`).**
- Profiled `phy_set_chanfreq` (~980 µs) with temporary linker wraps: the cross-object callees timed with the cycle counter, and `ets_delay_us` per call site. Calls inside `phy_rfpll.o` cannot be wrapped.
- Largest items: a fixed 300 µs `ets_delay_us` at the end of `phy_set_rfpll_freq`; `phy_set_rx_gain_table` (~160 µs, rebuilds the RX gain memory from the DC tables); `phy_wifi_set_tx_gain_new` (~85 µs, the TX gain table); 14 `phy_i2c_writeReg_Mask` + 11 `phy_i2c_readReg` (~75 µs); `phy_freq_i2c_data_write` (~46 µs). Settle (`SETTLE`, 100 µs) is outside it.
- The 300 µs wait is redundant: right after it, `phy_wait_rfpll_cal_end_new` restarts the PLL calibration itself, waits 20 µs and checks the VCO code (retrying up to 10 times while it reads 125–130). With the wait skipped, spurs land within 4 kHz of their frequency after 50–350 MHz jumps (300 captures, none off; the stock sequence had 2 off-frequency captures in 300, both raised-floor bursts).
- Now skipped while `radio_tune` runs channel setup (`--wrap` of `ets_delay_us` and `phy_wifi_set_tx_gain_new`, gated by a flag): the 300 µs wait and the TX gain table. `c5_cal_restore` no longer rebuilds the gain table itself, since channel setup does (that was a duplicate ~160 µs per hop in `CACHE` mode). Full-spectrum comparison against the stock sequence at five LOs: floor within 0.07 dB, no new lines, same DC.
- What remains in channel setup (~560 µs) is mostly the gain-table rebuild (~170 µs) and I2C register traffic. Further cuts would mean a PLL-only retune like the S3's (`phy_set_rf_freq_offset`), which skips the per-frequency settings that channel setup applies (band, pbus memory, RX compensation, the 5831 MHz filter change), so it needs care. (Done 2026-10-13: "PLL-only retune on the C5" above.)

**Tune time on the C5, remeasured (2026-10-23): ~230 µs per hop, two-thirds of it analog I2C and fixed delays.** Temporary instrumentation (not kept): cycle counts around each step of `tune_locked`/`pll_retune`, and `--wrap` timing of `ets_delay_us` and the cross-object PHY calls (I2C, `phy_ckgen_5g_cal`, the `phy_chip_set_chan` callees). Calls inside `phy_rfpll.o` and through `phy_chip_i2c_writeReg.constprop` can't be wrapped. R1–R8 `GROUP`, gain 45, 3 s per setup. The instrumented PLL-only tune read 231–234 µs, 225 µs on the clean build. Wrapping `phy_write_gain_mem` adds ~0.35 µs per write, so the gain-table numbers below come from a pass without that wrap.
- Settle: the capture's wait for `SETTLE` (100 µs) averages 0.9 µs (the timer call), at `FFT 64` (DSP ~237 µs) as at `METRICS FULL`. The settle is fully hidden behind the DSP. The tune itself is not overlapped: it runs between the capture and the DSP, and all of it is CPU busy-waiting (I2C polling, `ets_delay_us`). At `FFT 64` the hop is tune 225 + capture 24 + DSP ~237 µs, so the tune is ~46 % of it.
- PLL-only retune (`TUNESKIP 3`), per hop:

  | Step | µs | Inside it |
  |---|---:|---|
  | `phy_set_channel_rfpll_freq_new` | 160–165 | 2 × `ets_delay_us(20)` (PLL calibration waits, always exactly 2: no VCO retries seen), plus 5, 5, 2, 1 µs delays: 54 µs. I2C: 5 writes (1.75 µs each), 5 reads (1.83), 13 masked writes (3.6, read-modify-write): ~65 µs. `phy_ckgen_5g_cal` 26 µs (I2C through an unwrapped local helper). The rest, ~15–20 µs, is CPU. Inclusive sub-calls: `phy_set_freq_i2c_new` 17, `phy_freq_mem_change_5g_` 10.5, `phy_band_change` 4.5 |
  | gain table replay | 33 | 84 `phy_write_gain_mem` at 0.35 µs: 29.7 µs; then `phy_agc_max_gain_set` |
  | `phy_set_pbus_mem` | 13.6 | |
  | `phy_xtal_duty_set` | 7 | 1 write + 1 masked write (5.4 µs) |
  | `phy_rfpll_set_adc_rate` | 5.5–7 | |
  | `adc_path_set` | 3.2 | |
  | cal cache restore | 2.1 | |
  | `gain_apply`, PHY lock | 0.7, 0.8 | |
  | RX path re-apply (only with `TUNESKIP 1`) | 22 | 4 delays (6.5 µs) |

  So the PLL-only retune is bounded by the analog I2C bus (~90 µs with ckgen's) and fixed delays (~54 µs). Both are inside libphy. The CPU part we control (gain replay aside) is ~25 µs.
- Full channel setup (`phy_set_chanfreq`; every 2 s, and with `TUNESKIP 0` every hop): 441 µs when it runs every hop (`TUNESKIP 0`, code cached), 520–630 µs as the 2 s full tune. It runs from flash, and by its next turn its code is evicted from the cache. Total tune with RX path and gain: 473 µs vs 575–710 µs. Inside it, inclusive: `phy_set_rx_gain_table` ~160 µs warm, ~220–235 cold (the 84 gain-memory writes, ~30 µs, included); `phy_freq_i2c_data_write` 40–51; delays 73 (2 × 20 µs PLL calibration, 12 others); wrapped I2C 81 (6 writes, 11 reads, 14 masked writes); `phy_ckgen_5g_cal` 26; `phy_rx_pkdet_dc_cal` 12–35; `phy_set_pbus_mem` 13.5; `phy_force_txrx_off_new` ×2 7.6; `phy_cfg_tx_magtrk` 3–15; `phy_tsens_temp_read` 3–9; `phy_xtal_duty_set` 7. Then the RX path re-apply: 22 µs warm, 40–60 cold. Compared with 2026-10-08 (~560 µs), the same picture: the gain-table rebuild and I2C.
- Outliers: one full tune in ~3800 took 6.2 ms, all of it in a single I2C write (5.4 ms), presumably an interrupt or another task. PLL-only tunes peak at ~300–350 µs.

**RSSI smoothing and the FFT-only capture (2026-10-23).** `FFT` now sets the capture to 4 × the FFT size and 4 Welch segments in monitor mode too (as RotorHazard mode always did); the web UI's Scanner controls only offer the FFT size, 64–1024. With that the rotation rate runs ~60 /s (`FFT 1024`) to ~340–460 /s (`FFT 64`), and the `METRICS FULL` EMAs were a weight per update (RSSI α 0.25, clear floor α 0.02): 58 ms and 0.83 s at 60 /s, but 9.5 ms and 0.14 s at 364 /s, while the raw RSSI is noisier there. Empty channels, R1–R8 `GROUP`, gain 45, scatter of the per-update values over 4 s:

  | FFT | Rotations/s | Raw RSSI sd | Smoothed, old α 0.25 | Smoothed, τ 100 ms |
  |---|---:|---:|---:|---:|
  | 1024 | 60 | 0.28–0.40 dB | 0.11–0.24 dB | 0.09–0.32 dB |
  | 256 | 182–185 | 0.55–0.68 | 0.21–0.30 | 0.13–0.29 |
  | 64 | 341–364 | 1.06–1.32 | 0.40–0.52 | 0.12–0.24 |

  (R3, Wi-Fi channel 149, left out: 1.1–1.6 dB raw, bursty.) Now both are time constants (`EMA <rssi_ms> <clear_ms>`, `smooth_channel` in `scanner.c`): RSSI 100 ms, which follows a pass (90 % of a step in ~0.23 s) and gives the same ~0.1–0.3 dB at every FFT size; what is left is the slow wander of the floor, not per-update noise. The clear floor is 2 s, as a slow baseline of the empty channel that interference under the 6 dB signal threshold moves less (a judgement, not measured). RotorHazard mode and `METRICS RSSI|SNR` don't use either: their levels are coded per hop and filtered by `LEVELFILTER`. The time-averaged peak/center/OBW (`AVG`, 2^-shift per hop) is still a per-hop weight.

**Are the periodic full tunes needed? (2026-10-23): no change in 10 minutes without them.** Temporary test build (not kept): a `TUNESKIP` bit 3 that stops the periodic full tune and the gain slots' 20 s expiry. A full tune still followed every calibration, including one after PHY tracking. A `GAINCHECK` command made each slot's next PLL-only hop build a fresh table (`phy_set_rx_gain_table`), compare it with the slot entry by entry (and the AGC max gain, `phy_param+292..294`), then replay the slot again, so a check refreshed nothing. R1–R8 `GROUP` (4 LOs), gain 45, `METRICS FULL` at 4 × 1024, `RECALMODE CACHE`, the board's own antenna, no VTX. Sequence: 60 s normal, 600 s without full tunes (a check every 60 s), 20 s with `TUNESKIP 0` (full tune every hop), 60 s normal.
- Gain tables: all 4 LOs matched a fresh build bit for bit at every check, up to 550–608 s old. 0 of 84 entries differed, AGC max 77,77,83 throughout. PHY temperature (`phy_param[0]`) 50–52 against 50 at the last calibration. Tracking never recalibrated (the threshold is a 30-unit difference): its DC count stayed at its 3 boot runs.
- Levels (1 s means, dBFS): the last minute without full tunes vs the normal phase after it (20–60 s in, all tables rebuilt): RSSI and floor within ±0.12 dB on every channel. The run-to-run spread of the 1 s means is 0.07–0.3 dB. Over the 10 minutes the per-minute floor wandered by ≤0.35 dB with no trend, as much as between the normal phases 11 minutes apart. The `TUNESKIP 0` phase read +0.27 (R1/R2) and −0.30 dB (R5–R8) off both PLL-only phases. A 20 s dry run showed the same offset, so it is the full vs PLL-only difference noted 2026-10-13 (0.1–0.3 dB), not staleness.
- Why: the table build (`phy_set_rx_gain_table` → `phy_gen_rx_gain_table`, `phy_wr_rx_gain_mem`) reads the band (`phy_param+42`), the LO's frequency index and the DC/calibration areas (+0x138…+0x390). It calls no temperature read, and no load from `phy_param+0` (the temperature) was seen in a quick look at its disassembly. So the table should only change when the calibration changes, and every calibration already invalidates the slots (`cal_gen`) and makes the next tune a full one.
- Not covered: a large temperature change (one that makes tracking recalibrate: that path was tested 2026-10-10, forced every second), Wi-Fi driver activity, and the other per-LO settings the full tune applies (packet-detect DC cal, DC memory clear, AGC). The levels showed nothing from those over 10 minutes.
- Done: the C5 runs a full tune only after a fresh calibration (ours, or after PHY tracking's) and on the first tune. Gone: the 2 s interval, handing the full tunes to the plan's LOs in turn (`radio_set_plan`, also dropped from the S3 and the scanner) and the slots' 20 s expiry: a slot is valid until `cal_gen` changes. LOs without a slot build their own table on their first PLL-only tune, as before. The S3 keeps its 200 ms full tune (not measured there).

**Peak, center and occupied BW are time-averaged (2026-10-08).**
- With a VTX on R1 (SNR ~42 dB), the per-snapshot values scattered: peak sd 1.3 MHz, centroid sd 0.84 MHz, −10 dB width mostly 0.2–1.1 MHz. Recomputing them in Python from raw captures gave the same numbers, so the arithmetic was right; the definitions were the problem. A capture is 51 µs, less than one 64 µs line, and the carrier sat at about +1.5 MHz (picture level) with ~5 µs dips to −3.5 MHz (sync) every line, so each snapshot saw one or two of those.
- Now (see §4.5): most occupied frequency +1.42 MHz (sd 0.02), center −0.05 MHz (sd 0.07), 99 % band −4.26 … +4.73 MHz (8.98 MHz, sd 0.09). Channels without a signal report no center. Cost ~70 µs per hop (metrics 0.33 → 0.40 ms, independent of the weight) and ~4 KB static RAM. Those numbers are at weight 1/32; the default is now 1/128 (`AVG 7`).
- The frame's `obw_hz` (u32) is now `obw_lo_khz`/`obw_hi_khz` (two int16, vs channel nominal); the UI shows "OBW 99 %" and draws the band in the zoom view.

**Board spurs on the C5 (LO sweep, 2026-10-08).**
- Method: scanning stopped, dummy load on the antenna port, manual gain 40, `RECALMODE ONCE`. LO 5600–5975 MHz in 5 MHz steps; at each LO, 4 × 9180-sample `RAWIQ` captures at 80 MS/s, 2048-point Hann FFTs (39 kHz bins), averaged. A line is a bin ≥ 6 dB over the median of the surrounding ±1 MHz, with |offset| 0.4–30 MHz from the LO. A board spur is a line fixed in RF that is seen from ≥ 75 % of the LOs that cover it; LO-relative lines and IQ images move with the LO and drop out.
- In `spurs_khz` now: **5600, 5680, 5712, 5760, 5920 MHz**, each 7–10 dB over the floor (up to 15 dB at some LOs) and seen from 5/6 to 11/12 of the covering LOs. 5600/5680/5760/5920 are multiples of 80 MHz; 5712 (×119) and 5760 (×120) are 48 MHz crystal harmonics.
- Weak or intermittent, not masked: 5616, 5664 and 5808 MHz (48 MHz × 117/118/121), seen from only 3–4 of 12 covering LOs, at 6–12 dB. 5840 and 5856 MHz did not show up with the dummy load (5856 was seen at bring-up with an antenna).
- Effect on channels (`spur_guard_hz` 60 kHz; masked bins are left out of the floor, peak and centroid, and RSSI fills them with the window mean): 5920 MHz is 3 MHz from R8 (5917), inside its ±5 MHz RSSI window, and 5760 MHz is 9 MHz from R4 (5769). Both channels are always flagged `SPUR` (a spur within ±12 MHz of the channel). No other channel has one of these spurs within ±12 MHz.

**Rotation throttle and radio power-down on the C5 (2026-10-17).** Rotations are capped (`THROTTLE`, `scanner.c`; 1100 /s for these measurements, the default since 1050 /s); the wait blocks on a timer, and `main.c` clears `PCR_CPU_WAIT_MODE_FORCE_ON` so WFI stops the CPU clock. `PHYIDLE <depth> [min_us]` (debug, default 0) also powers the radio down for the wait (`radio_idle_enter`/`_exit`), waking it early enough to be retuned and settled (`SETTLE`) by the next rotation, from the recent average wake-up time; a wait too short for that is skipped (`PHYIDLE?`: counts and times). Setup: one LO (R1), `METRICS RSSI`, `FFT 64`, `CAPN 256`, gain 45, hop ~0.28 ms; USB current at 5.23 V from the FNB48 meter's own energy counter over 60 s (its 4 Hz samples alias with the on/off cycle: one 20 s run read 27–77 mA).
- Depths: 1 = `phy_pbus_xpd_rx_off` (8 µs down, 24 µs up: the RX path on again, plus the gain, which turning it on resets); 2 = `phy_close_rf`, then `phy_wakeup_init` (~130 µs), the LO's cached calibration and the full channel setup (12 µs down, ~595 µs up, max ~680; rarely ~1.4 ms, a recalibration); 3 = 2 with the modem clocks off too (`esp_phy_common_clock_disable`); 4 = 3, but woken with the calibration and a PLL-only retune plus the RX path (~380 µs up, max ~730).
- Current (mA), no power-down / depth: 1100 /s: 93.1, depth 1 93.8, depth 4 80.5 (vs 92.4 the same session); 950 /s: ~91 / depth 2 82.3; 900 /s: 90.9 / depth 2 77.5; 800 /s: 90.6 / depth 2 70.2, depth 4 65.3; 487 /s: 88.2 / depth 2 52.2, depth 3 51.0. Unthrottled (~3100–3500 /s): 99.4. Scan stopped: 90.4.
- So the RF is ~60 mA of the ~90; the CPU and modem clocks are a few. Saving ≈ 60 mA × (period − c) / period, with c ≈ 830 µs at depth 2 and ≈ 730 µs at depth 4 (hop, power-down, wake-up and settle at full current). The wait has to cover down + up + settle: ≥ ~710–800 µs at depth 2 (rotations ≤ ~950 /s with this hop), ≥ ~500 µs at depth 4, which fits the 1100 /s cap (~630 µs left): −12 mA there.
- **Open: a gain step.** After the first power-down (depth 2 or 4) the floor reads ~1–2.4 dB higher and stays so with `PHYIDLE 0` until a reboot: −59.1 → −56.7 dBFS (RSSI, LO 5650); in `RAWIQ` at LO 5700 the board spurs rose with the floor (10.0–10.7 vs 10.4 dB over it), so it is gain, not noise. After a power-down it read −56.6…−56.7 on every boot, the boot value −57.1…−59.1. Something `phy_wakeup_init` sets differs from the boot state and neither tune restores it. Not checked with a VTX, nor with more than one LO; PHY tracking (1 Hz) may run while the RF is off.

**Idle power on the C5 (2026-11-14).** While nothing was scanned (boot in lap timer mode, the host timeout, `SCAN STOP`) the radio stayed powered and receiving, the PHY's tracking timer ran and the CPU stayed at 240 MHz: ~91 mA. USB current at 5.23 V from the FNB48 (20–30 s per step, sample averages; a steady load, noise ~±0.2 mA), monitor mode with the scan stopped, cumulative from the top except where noted:
- Radio on, not scanning: 92.4 mA (scanning R1–R8: 97.0). `phy_close_rf`: 24.6. Modem clocks off too (`esp_phy_common_clock_disable`): 24.0. `esp_wifi_stop` instead of both: 23.0 (also stops PHY tracking).
- CPU clock, RF and modem clocks off: 240 MHz 24.0, 160 21.7, 80 19.9, 40 18.8 (all from the PLL), 48 MHz from the crystal 14.5, 24 MHz 13.0, 12 MHz 12.2. With `esp_wifi_stop` and 48 MHz: 14.0. Leaving the PLL takes its 240/160 MHz outputs off the clock tree; the PLL itself stays on (the C5's USB PHY runs from it, `USB_SERIAL_JTAG_LL_PHY_DEPENDS_ON_BBPLL`; IDF keeps it while a USB host is there, and `radio_sleep` holds a reference too, for the UART and RMT). USB answered at every step down to 12 MHz.
- Light sleep: not with USB connected (`SOC_USB_SERIAL_JTAG_SUPPORT_LIGHT_SLEEP` is a TODO on the C5, IDF-6395). The FreeRTOS tick (1 kHz) costs at most the 2.3 mA that 48 → 12 MHz saved; tickless idle needs `CONFIG_PM_ENABLE`, not tried.
- Idle mode as built (`radio_sleep`/`radio_wake`, `scanner.c` `IDLE_AFTER_US` 1 s, or at once on `SCAN STOP`): `esp_wifi_stop` + the crystal. Boot idle in lap timer mode 13.7–14.4 mA (was 91.2), monitor mode with the scan stopped 15.1 (was 92.4). Wake-up ~4.0–4.1 ms (`wake_us`). After waking: R1–R8 at 61 rotations/s, 4.04 ms hops as before; empty-channel RSSI −57 to −59 dBFS (the boot range); `RAWIQ` at 5800 MHz rms 2.05 counts idle vs 2.2–2.5 scanning; rh_check from boot idle: 8 nodes in 2 s, R1–R6 at ~1.5 ms per seat update, no comm errors; the host timeout and `SCAN STOP` in lap timer mode both read `idle` 1.
- **A reset trap:** the first build hung on a USB (RTS) reset while idle (RotorHazard's port open, DTR and RTS cleared): USB dead until RESET. With the clock switch skipped (Wi-Fi stop only) the same open rebooted normally, the bootloader's `SPI mode`/`load:` banner on the port. Cause: when the CPU leaves a PLL output, `rtc_clk_cpu_freq_set_config` gates it (`esp_clk_tree_enable_src(..., false)`); the reset keeps the PCR gate, and the bootloader, which switches to PLL_F240M without ungating it (that call is `#ifndef BOOTLOADER_BUILD`), hangs. `radio_sleep` takes a reference on that output, so it stays ungated: boot idle 13.7 mA with it (no measurable cost), and the RotorHazard open from idle reboots normally.
- Seen once, not followed up: after a `phy_close_rf` and `radio_idle_exit(3)`, the radio-on idle current read 85.5 instead of 92.4 mA (the same session); maybe related to the gain step after the first power-down (above).

**GPIO outputs at boot (2026-10-17).** For boards with an antenna switch on a GPIO (the Waveshare ESP32-C5-Zero: GPIO26, internal or external antenna). `src/gpio_out.c`: each GPIO is unused (left alone), low or high; `GPIO <n> NONE|LOW|HIGH` drives it at once, `GPIO SAVE` stores the settings, and `app_main` applies them right after `nvs_flash_init`, before the radio starts. Stored in base 3 by GPIO number, 40 GPIOs per `u64` (3^40 < 2^64): one NVS entry (`gpio0`) on the C5, two on the S3; a word with no pin in use is erased. Not available: USB (C5 13/14, S3 19/20) and whatever IDF reserved at startup (`esp_gpio_is_reserved`: flash, C5 16–18/20–22). Static RAM: 32 bytes (masks, not per-pin bytes). Back to unused at run time is `gpio_reset_pin` (pull-up on, input and output off). Tested on the C5: set, save, `REBOOT`, the saved pins come back; in both modes. Web UI: menu → GPIO Configure.

**2.4 GHz band on the C5 (2026-11-07).** `CHANNELS` with one channel in 2400–2500 MHz (the web UI's "2.4 GHz band", `2G4=2440`) samples the real ISM band: two LOs, 2420 and 2460 MHz, ±40 MHz each at 80 MS/s, no channels measured, spectra only (~130 rotations/s at `FFT 1024`, ~3.8 ms hops). Full channel setup on every tune (the PLL-only retune is 5 GHz only), one calibration at 2440 MHz for both LOs, the PHY's own 2.4 GHz ADC rate and filter mode (`adc_path_set` leaves them), analog filter code 0: flat to about ±28 MHz from each LO, so the stitched band is flat over 2395–2485 MHz. Orientation checked: a frequency-hopping signal in the 2420–2460 MHz overlap shows at the same frequencies from both LOs.
- Board spurs, LO sweep (50 Ω load on the antenna connector, gain 45, `IQCORR` not applied: `RAWIQ`). Wi-Fi and Bluetooth still leak in, so each bin is the **median** over many captures (bursts drop out), with its occupancy (fraction of captures > 6 dB over the floor). Pass 1: LO 2370–2510 MHz in 5 MHz steps, 24 × 16380-sample captures per LO, 4096-point Hann Welch (19.5 kHz bins). Pass 2, ~5 min later: LO 2372–2512 MHz (grid shifted 2 MHz), 96 captures per LO. Pass 3: 400 captures at each plan LO (2420, 2460), 3 dB threshold. A line: median ≥ 5 dB over the ±1 MHz running median, |offset| 0.3–28 MHz from the LO. A board spur: a line fixed in RF seen from ≥ 90 % of the LOs that cover it, in both passes.
- Found (both passes; frequencies within 8 kHz of the harmonic): **2400** (50 × 48 and 60 × 40 MHz; 11–19 dB, 17.5 from LO 2420, occupancy 0.96), **2440** (61 × 40; ~7–8 dB), **2448** (51 × 48; ~8–10 dB), **2480** (62 × 40; ~6–10 dB), **2496** (52 × 48; ~22 dB, occupancy 1.00; 15 dB in LO 2460's roll-off at +36 MHz), and outside the band shown 2360 (59 × 40) and 2520 (63 × 40), ~6–7 dB. All five in-band ones are seen from the plan's LOs; in `c5_spurs_khz` now (panorama ticks only: the 2.4 GHz plan measures no channel).
- Not spurs: lines at a fixed offset from particular LOs (±5, ±15, ±25 MHz; the same offset from LOs 80 or 120 MHz apart, so likely LO × ADC-clock products) moved when the grid shifted; none was seen from more than 4 of 58 LOs, and none from 2420 or 2460. No Wi-Fi or Bluetooth shape survived the medians.

Next steps, in order:
1. ~~**Capture latency**~~ (done 2026-10-08: 1.79 → 0.13 ms per capture, see "Capture latency on the C5" above).
2. ~~**DSP**: merge FFT stage 1 into the windowing pass, and special-case the twiddle-free butterflies (j = 0)~~ (tried 2026-10-08, not kept: together they saved ~50 µs of a 4.9 ms hop, not the ~0.2–0.3 ms estimated).
   - Merging stage 1 into the windowing pass (bit-exact on the host at 64–1024 points) moved its cost instead of removing it: FFT 1935 → 1576 µs, but prep 881 → 1185 µs, and the same with the merged loop in IRAM. Stage 1's cost is its arithmetic, not the extra pass over memory.
   - Exact j = 0 butterflies (no multiplies, ties to even): FFT 1935 → ~1915 µs; host bias at 1024 points 0.0042 → 0.0029 LSB; `FFTEVAL` vs R4 unchanged (+0.002 dB, 0.080 dB rms).
   - The kernel is near its limit for scalar code: ~90 cycles per radix-4 butterfly at 240 MHz (12 multiplies plus loads/stores). Real savings would come from doing less work: `FFT 512` (roughly halves the FFT, 156 kHz bins) or fewer Welch segments (`SEGMENTS`), or from the tune (`phy_set_chanfreq`; 1.2 → 0.68 ms since, see "Tune time on the C5" above).
3. ~~**Calibration.**~~ (done 2026-10-08: per-LO calibration cache, now the C5 default; see "Calibration on the C5" above). ~~Image level~~ (measured 2026-10-10 with a VTX, and now corrected digitally; see "Image rejection vs IQ calibration on the C5" above).
4. **RF characterisation** (Phase 0-C5 step 2): ~~board spurs by LO sweep~~, ~~the real width of filter code 0~~ and ~~whether R8 (5917 MHz, above esp-sdr's validated 5150–5895 MHz) is usable~~ (done 2026-10-08, see "Analog filter and R8 on the C5" above). Still open: alias rejection (R3 seen from LO 5677 at −24 MHz), which needs a strong signal 40–80 MHz from the LO (a VTX). Board spurs can't measure it (an 80 MHz comb: a spur's alias lands on another comb line). Measured with a VTX (2026-10-21, "The 5830/5831 MHz skirt is the ADC rate and a digital filter"): at the 5 GHz default (ADC rate 0) a VTX 50–60 MHz from the LO aliases only 24–30 dB down, which explains R3 from LO 5677 at −24 MHz; ADC rate 1 with filter mode 8 (option C) puts those aliases below the noise.
5. **Profile.** Finalise `c5-race` (pair vs. single mode, filter code, windows), then run the Phase 1 acceptance criteria with real VTXs.
6. ~~`BOOTLOADER` on the C5~~ (done 2026-10-08): the board enters ROM download mode, esptool connects with `--before no-reset`, and `--after watchdog-reset` returns to the app.
7. The S3 firmware picked up the shared changes (`BOOT_CHECK`, `rawiq_max`, `link_frame_wait`, the integer PSD/metrics/spectrum, the u32 frame timings). It builds but hasn't been reflashed or rerun on the S3; its S16R is still the SIMD radix-2 kernel.
   - **PHY lock and stale-calibration detection on the S3.** The S3 runs the same 1 Hz PHY tracking, and `radio_s3.c` tunes and calibrates without `phy_get_lock()`, so the hang seen on the C5 (see "PHY tracking on the C5") can happen there too. Take the lock in `radio_tune`; for stale detection, esp-sdr wraps `set_rx_gain_cal_dc` (10 word arguments) on the S3. Check first whether the S3's tracker recalibrates RX (its `phy_param_track_tot` callees), and reproduce with the threshold forced low as on the C5.
   - **Test whether `RECALMODE CACHE` would help the S3.** On the S3, `CACHE` currently behaves like `EVERY` (no cache; its calibration snapshot layout is uninvestigated, §4.4). First repeat the C5 comparison of `ONCE` vs `EVERY` there: DC offset per LO across the band, and bursts of raised floor (dummy load, single mode, several `RECAL`s). If `EVERY` is clearly better, find what the S3 calibration writes (diff its `phy_param` areas as on the C5) and port the cache; if not, keep `ONCE`.
8. **Bad first calibration after boot on the C5.** In 4 of 8 reboots the first calibration of LO 5677 left ~20 dB image rejection (mostly an I/Q gain error, Q ≈ 1.2 × I); `RECAL` always fixed it (37–40 dB). `CACHE` keeps a bad entry until `RECAL` or a tracking recalibration. `IQCORR` hides it from the scanner, but `RAWIQ` still shows it, and it may be related to the bursts of raised floor seen in the first ~20 calibrations of a session under `ONCE` ("Calibration on the C5"). Find out whether it is the first calibration after boot or the first per LO (log the IQ words at +222 per calibration), then fix it (e.g. a throw-away calibration in `radio_init`, or recalibrate when the IQ words are implausible).
9. **IQ correction cost.** `IQCORR` adds ~0.17 ms per hop at 1024 points (3 multiplies per sample for the moments in pass 1, 2 in pass 2). Once a hop's estimate has settled, the moments could be updated on every Nth capture only, leaving just the pass-2 multiplies. ~~Per-segment soft-float setup~~ (done 2026-10-13: IQ coefficients once per capture, integer means; see "Per-segment setup in `psd_compute`" above).
10. **Revisit the IQ part of the PHY calibration.** With `IQCORR`, per-LO IQ calibration (a transmitted loopback tone each time) matters less. Options measured with the VTX: IQ once at the band center then DC-only per LO matched per-LO IQ; startup IQ only (esp-sdr's policy) gave ~20 dB, which `IQCORR` should now fix up as well (untested). Either would also shrink cache entries to the DC tables.

**"RotorHazard mode" renamed lap timer mode (2026-10-25).** As a courtesy to the
RotorHazard developers: our feature is a lap timer that also works as a
RotorHazard node, not a copy of their project, so it no longer carries their
name. The web UI's menu says "Lap timer mode", the seats card "Timer seats",
and the Receiver card says the device is also a RotorHazard node (linked) that
supports up to 8 seats in a full lap timer. The web code went from `RhModel`,
`views/rh.ts` etc. to `TimerModel`, `views/timer.ts`, `uiMode: "timer"`; the
settings and thresholds saved under the old names are not carried over. In
the firmware the `CONFIG SAVE` defaults moved from NVS blob `rh` (version 3)
to blob `timer`, restarting at version 1 (`timer_saved_t`); an old `rh` blob is
ignored, so a board boots with the built-in defaults until the next save. The
protocol keeps its name where it is RotorHazard's: `PROTOCOL RH`,
`proto/rh.ts`, `RhLink`, `firmware/src/proto/rh.c`.
The entries above keep the old name.

**Scanner yield (2026-10-26).** In lap timer mode with R1–R8 (4 LOs) the web
UI's updates/s (one seat's `loop_us`, the last update interval) read ~510 /s
and sometimes 400–430 /s. A rotation (~1.95 ms) is longer than the throttle's
slot (952 µs), so the scan task never blocked there, and every 20 ms it ran
`vTaskDelay(1)` to let lower-priority tasks run; that waited for the next
1 ms tick, ~0.25–0.5 ms late (up to 1 ms) in the rotation it landed in.
Sampling seat 1's `loop_us` every 5 ms: 8.8 % of intervals late (the shown
rate up to −107 /s, −21 %; one −175 /s), repeating every 20.2 ms; the mean
rate 504 /s against the 515 /s usually shown. `THROTTLE 480` (the task blocks
every rotation, which counts as its yield) removed them. With 8 seats on one
frequency (1 LO) the scan blocks in the throttle every rotation: 947–960 µs,
the rate within ±0.8 % of 1050 /s. Now the task yields once a second when the
throttle hasn't blocked, sleeping 100 µs on the throttle's `esp_timer`
instead of waiting for a tick, and at once when the FreeRTOS timer task is
ready (`eTaskGetState`, once per rotation: ~2 µs; every hop cost ~8 µs per
rotation). The only tasks below the scanner (priority 4) are the idle task,
the timer task and `app_main`'s; the command (6) and link (5) tasks are above
it. After: R1–R8 1962–2088 µs at 5 ms sampling (2088: the yield, +113 µs),
none late, median 1975 µs (1967 before, 1970 with the once-a-second yield
alone); one frequency unchanged. Polling faster than the UI's 100 ms slows
the scan itself (the command and link tasks preempt it): every 1 ms,
~2040 µs; as fast as possible (~10 kHz), ~2.7 ms.

**Telemetry rotation rate (2026-10-26).** Monitor mode's rotation rate (the
web UI's Rotation rate) bounced between 59.0 and 64.0 /s with R1–R8, against
a true 61.0 /s: it counted the rotations ended in each telemetry window (15 or
16 of 16.2 ms) over the window's length, 250–254 ms (the check runs between
hops). It is now the window's whole rotations over the time from the first's
start to the next one's (`w_rot_from`, `rotation_start`); a window that ends
no rotation keeps the last rate, a stopped scan reads 0. R1–R8: 60.8–61.1 /s;
one channel (`FFT 1024`): 265.6–266.5 /s; `FFTTYPE R4` (one rotation per
~271 ms window): 3.7 /s.

**Marshal page laps against live laps (2026-11-29).** A RotorHazard developer
reported that the lap times on RotorHazard's marshal page differ from the ones
recorded live. The marshal page recalculates every lap from the saved RSSI
history (`processRXData`, `marshal.js`, the same in 4.5.0 and their main
branch) as soon as EnterAt/ExitAt change, Auto Adjust runs or the graph is
tapped: a crossing from a point above EnterAt to the first below ExitAt,
timed at the middle of the first and last points at its highest level. The
history is the server's list of the node's peaks and nadirs, one per poll
(`READ_LAP_EXTREMUMS`; `PeakNadirHistory` in `BaseHardwareInterface.py`).
RotorHazard's nodes match it: they time a pass by that rule (`RssiNode.cpp`)
and keep only the highest unsent peak and lowest unsent nadir (equal peaks
merge their spans), so a crossing's top always reaches the server. Ours did
not, for two reasons: the pass is timed on the plateau (`PLATEAU 2`) while the
history carried only the exact peak, and the queues (8 peaks, 8 nadirs)
dropped their oldest entry when full.
- Replay: the two flight captures of 2026-10-27 (`laps-1`, `laps-2`, R1 at
  1050 /s, every other update used, ~525 /s as with R1–R8), through `lap.c` on
  the host, polled every 105 ± 5 ms like the server (pass stats, then one
  extremum), the history built with RotorHazard's own `PeakNadirHistory` and
  recalculated with its unmodified `marshal.js` in node, at 4 threshold pairs
  (120/100 … 90/75). Median filter, plateau 2: 0–16 laps per run moved
  3–43 ms. Plateau 0: all within 0.5 ms, also at 250 ms polls. Either way a
  pass peaking exactly at EnterAt had no marshal lap. EMA filter: the history
  ran at the poll rate and lost entries; the marshal page found 7–32 of 31–64
  live laps and moved most of those, up to 457 ms, at either plateau.
- Race 2 on rotorhaz.lan (RotorHazard 4.5.0, firmware d7a9161, built-in
  defaults: median, plateau 2, gain 45; R1, EnterAt 120 / ExitAt 100), 15
  passes, saved through the run page's Save Laps and recalculated from the
  database with `marshal.js`: 14 matched, 10 of them moved 3–18 ms (median of
  all 8 ms; −15.8 to +17.9, both signs), 4 within 1 ms. The 15th (peak 120)
  had no marshal lap: the board starts a crossing at EnterAt or above, as
  RotorHazard's nodes do, the marshal page above it. History 5.4 entries/s, so
  nothing was dropped.
- Queue options, prototyped in the replay with the plateau rewrite (EMA, 105 ms
  polls): RotorHazard-style slots kept 26–49 of 31–64 laps (double crossings
  100–300 ms apart need peak, nadir, peak: ~3 reads), history delay p95
  ~0.2 s; a 16-entry merging queue kept all but 0–3 and showed 1–9 extra
  (passes that ended two in one poll, which the server records as one live
  lap), delay 1.2–1.6 s while full (2.4–3.6 s at 250 ms polls: the history
  still queued when a race stops is lost); slots plus a list of crossing tops
  did as well as the queue with the slots' delay (p50 0.12 s, max 0.9 s). Chosen: the
  merging queue (it keeps the dips and humps inside a crossing on the graph)
  and removing EMA, which release 1.0 is unlikely to need; with the median the
  queue rarely fills.
- Now (claude-laptimer.md, "History and the marshal page"): a peak starts and
  ends with each crossing; a crossing's entries are held until it ends, then
  its first and last peaks within the plateau are set to the peak level over
  the plateau's span; one 16-entry alternating queue merges its shallowest
  wiggle when full and never a crossing's top or the nadir after it.
  `LEVELFILTER` is gone (firmware, `CONFIG?`'s `level_filter`, web UI,
  simulator); the `timer` blob keeps its layout with that byte saved as 0 and
  ignored. Replay with the new `lap.c` (median, plateau 2, 105 and 250 ms
  polls): every lap within 0.5 ms except, in `laps-2` at three of the four
  pairs, one pass whose peak equals EnterAt; history delay p50 ~0.27 s (105 ms polls) and
  ~0.4 s (250 ms). Seat 1064 → 988 B; static RAM below the RF dump bank 144 B
  free (16 B before: the EMA code left IRAM; the queue merge and the crossing
  end run from flash).
- Race 3 on rotorhaz.lan with it (firmware 7b749a9-dirty, otherwise as race 2:
  R1, 120/100, median, plateau 2), 15 passes, saved and recalculated the same
  way: all 15 matched within 1.0 ms (−1.0 to +0.5, median 0.5), with both
  RotorHazard 4.5.0's `marshal.js` and their main branch's. Peaks 121–141, so
  none at EnterAt. History 4.6 entries/s, times in order.
- Race 3's differences sat on +0.5 (5), −0.5 (5) and −1.0 (3), with −0.1
  and −0.4 once each: the sum of our pass time rounding down (0 or +0.5) and
  the server timing a poll's pass stats and extremum by the second read while
  the board measured each at its own request, in whole ms (0 or −1; the two
  off values probably came a poll later than their pass, so with another
  round-trip estimate; not recorded). `rh.c` now answers
  `READ_LAP_EXTREMUMS` from the time of the `READ_LAP_PASS_STATS` just before
  it (within 50 ms). Rounding the pass to the nearest ms instead would not
  help: the exact middle is a whole or half ms, so any whole-ms pass is off
  by 0 or 0.5 ms either way. Flashed (0634291-dirty): `marshal_collect`
  through RotorHazard's interface code, 0 errors in 936 reads.
- Race 4 with it (as race 3), 16 passes: 15 matched at +0.0 (6) or +0.5 (8)
  ms and one at −0.1, with both versions of `marshal.js`. The 16th (lap 5,
  peak 120 = EnterAt) had no marshal lap: RotorHazard's `>` in `marshal.js`
  and `calibration.py`. History 4.8 entries/s, in order.

**Partition table for OTA (2026-11-29).** Built the 2026-11-06 layout
(claude-firmware.md, "Partition table"): nvs 0x9000 0x6000 (unchanged),
otadata 0xf000 0x2000, diag (data 0x40) 0x11000 0xf000, ota_0 0x20000 and
ota_1 0x1a0000 at 1.5 MB each, storage (data 0x41, raw) 0x320000 0xe0000. Chosen
over the October layout because its flash coredump doesn't fit static RAM
(−912 B at 44539f5) and nvs keeps its offset and size; it also matches
FPVGateC5MK's nvs and otadata offsets. The update protocol itself, the crash
record and rollback are not built. Static RAM below the RF dump bank 144 B
free with either table; C5 app 693 KB, S3 592 KB, both well inside a slot.
`flash.sh`, `displayflash.py` and `pages_firmware.py` take offsets from
`flasher_args.json` and write `ota_data_initial.bin`. Flashed the C5 on
rotorhaz.lan over USB from the Pi (esptool 5.7.0 in its own venv,
`~/widscan58flash/`, RotorHazard stopped): all four parts verified, the board
booted with its settings, and RotorHazard 4.5.0 found 8 nodes after the restart.

**History stalled by a crossing that never ends (2026-12-05).** In a test
race on rotorhaz.lan with EnterAt 15 / ExitAt 10 and R1 reading 18–23, the
saved graph had only a couple of points until the thresholds were raised
above the signal; the live graph (`READ_RSSI`) looked right throughout.
Cause: `lap.c` held a crossing's peaks and nadirs until it ended (for the
plateau rewrite of its top), and `lap_pop_extremum` sends nothing past a
held entry, so a crossing that never dropped below ExitAt sent no history.
RotorHazard's nodes send theirs during a crossing. Now the hold lasts at
most `LAP_HOLD_MS` (2 s): after that the crossing sends what it holds and
the rest as measured, without the top rewrite, so the marshal page may time
such a crossing slightly differently from the live pass. Host test
`test_lap_history_long_crossing` (10 s at 18 ↔ 23, 15/10): nothing sent
before, sent from 2 s on after.
- Race 5 on rotorhaz.lan (firmware eb2ca17-dirty with the 2 s hold, R1,
  88 s, not saved; history read with the server's `current_race_marshal`):
  started at 15/10 with the level at ~22–60 between passes, then 120/70 from
  45 s. The 15/10 stretch had 4–24 history points per 2 s throughout (567
  points in all). `marshal.js`'s rule at 120/70 over the whole history found
  6 laps: the 3 flown at 15/10 (no live laps there, as expected) and the 3
  live laps after the change, at +0.0, +0.5 and +14.5 ms. The 14.5 ms one
  stayed above ExitAt 70 for ~2.1 s (peak 157, a dip to 126, a second hump
  to 149), so its hold expired and its top was sent unrewritten; the other two
  lasted ~1.4–1.5 s. Real crossings at a low ExitAt reach 2 s.
- `LAP_HOLD_MS` raised to 5 s for that. Entry times are the board's own,
  so a later send doesn't change them; a normal pass is ~5 entries, well
  under the 16-entry queue. Cost: a never-ending crossing's graph lags up to
  5 s, and its first 5 s (~18 entries at race 5's rate) merge a couple of
  1–2 dB floor wiggles; a race stopped during a hold loses up to 5 s.
- Race 6 (firmware with the 5 s hold, R1, 121 s, not saved): 15/10 from the
  start, EnterAt 120 at 68 s (a typo, 12020, at 54 s was rejected by the
  server's range check and never reached the board); ExitAt stayed 10, so
  the crossing never ended. History: 665 points, in order, through the whole
  race; 1–3 per 2 s only at 46–72 s, with the drone sitting at 40–49 (inside
  the 1 dB hysteresis). `marshal.js`'s rule at 120/70 found all 8 passes
  (peaks 144–158), 4 before the switch and 4 after. No pass fell in the first
  5 s, so merging inside the hold wasn't exercised with a pass in it.
- Its one live lap came from the server's FORCE_END_CROSSING at race stop:
  pass peak 158 at 18.1 s, reported at 83.676 s. The pass was ~103 s old, and
  READ_LAP_PASS_STATS carries the time since the pass in 16 bits (as
  RotorHazard's nodes do), so it wrapped at 65.536 s:
  121.5 − (103.4 − 65.5) = 83.7. Only a crossing that lasts over 65 s can
  do this.
- Not flown again for the slow pass: race 6's ExitAt stayed 10 (the server's
  edit page, open since before 15/10 was set over the socket, still showed
  70, so only EnterAt was sent). Host test `test_lap_history_slow_pass`
  instead: a 2.1 s crossing shaped like race 5's 53.9 s lap; the recompute
  matches the live pass with the 5 s hold and is 125 ms off with 2 s.
- The threshold change itself: the server wrote ExitAt 70 first, then
  EnterAt 120 3 s later. In between EnterAt (15) was below ExitAt (70) with
  the level at ~45, so every other update started and ended a crossing: 27
  live passes, one per poll (~112 ms apart), all under the server's minimum
  lap. RotorHazard's nodes have the same start/end rule.

**Issue #1: nadirs between passes held or lost (2026-12-07).** The report:
a nadir on a quiet floor is queued only by a 4-code rise or the next
crossing, and `lap_reset` (`dir = +1`) drops the floor before the first
crossing; a host-timeout reset also discards the queue. All confirmed, but
it needs a quiet floor:
- Saved races 3 and 4 (drone flying, R1, 120/100): 21–97 history points
  between every pair of passes, nearly all below ExitAt, at most 2.8 s
  apart, and 47–59 after the last pass. The seats with no VTX went 15–39 s
  without an entry, so a quiet floor does stall the history.
- Board test (RotorHazard 4.5.0's interface code on rotorhaz.lan, seat 1 on
  R1, 55/45, passes made by `GAIN MANUAL` 45 → 60 for 1 s on the noise
  floor; script kept out of the repo). 0.9.1-dirty (df87d5f's lap.c): no
  entry during 10 s of floor after P1, the nadir arrived when P2 started;
  P2's nadir was lost to an 8 s host silence (reset); no floor before the
  first pass after each reset; the history ended at a peak. The marshal rule
  found 2 laps for 3 live: P2 and P3 merged into one lap timed between them.
- The issue's patch (leading nadir after a reset; with nothing queued, the
  nadir in progress outside a crossing is sent once 1 s old): host tests
  pass (27). On the board, same scenario plus a 70 s floor and P4: entries
  about once a second on every floor, a nadir below ExitAt within ~1–2 s
  after each pass and after the reconnect, no wrapped or future times, and
  the marshal rule matched all 4 live laps (within 1 ms).
- Left open by the patch: a floor that rose 4 codes above its nadir is a
  peak in progress (`dir > 0`), which is still not sent until it falls back
  (gaps of 6–7.5 s seen), and a steady peak over 65 s can still wrap its age.
  Neither affects the marshal rule (the nadir before it is sent). A
  host-timeout reset still discards the last ~1 s of queue, and the scan
  stops during an outage (passes missed).
- Race 7 (saved as the database's race 5) flown with the patch (R1, 120/70, 88 s, saved),
  recalculated with RotorHazard 4.5.0's unmodified `marshal.js` in node:
  7 of 8 live laps at +0.0 or +0.5 ms; the 8th peaked at 120 = EnterAt (no
  marshal lap, the known `>`). History 5.3 points/s (races 3–4: 4.6–4.8),
  in order, longest gap 3.1 s (a rising edge). The seats with no VTX still
  went 6–37 s without a point: their floor mostly sits in a peak in progress
  after a 1 dB rise, which the patch doesn't send. The nadir after a pass
  and after a reset are what the marshal rule needs, and those it sends.
- Extended (built): with nothing queued, the peak or nadir in progress is
  sent once 1 s old in either direction, also in a crossing past the 5 s
  hold (`pop_open`), and the next one then starts at the latest level. The
  patch's "goes on from the latest update" kept the old extreme's level, so a
  later entry could claim a level the signal no longer had (a long crossing's
  top 2 codes down still sent as the top: the new
  `test_lap_history_open_crossing` fails that way). Host tests 29/29, with
  `test_lap_history_open_peak` (a floor 5 codes up, then steady).
- Board, same scenario with the floor stepped up 2 gain steps (~7 codes)
  1.5 s after each pass and the reconnect, and a last 8 s pass: every floor
  sent within 1.0–2.9 s (the restart at the latest level lets 1-code jitter
  restart the 1 s wait); the normal passes' marshal laps within 1 ms of
  live. The 8 s pass: entries every second after the hold; marshal lap
  44.201 s against live 46.541 s, because its top touched 67 for 13 ms in
  a 65–66 crossing and past the hold no top is set (the marshal rule times
  the exact peak, the live pass the plateau). The same without the
  extension; real passes stay under the hold.

**Display: monitor mode's UI cost per complete update (2026-12-14).** CYD
with a C5 on the UART (R1–R8, 4 LOs), profiled per complete update (a
spectrum from each LO and a waterfall row) with timers around each stage and
LVGL's draw events (measuring build only). At `SPEC 1 96` (191 spectra/s)
the UI core was saturated: ~23.3 ms per complete update, ~42 shown per
second. Half of it was the value tags: ~22 redraws at ~0.57 ms each (the
text), because every graph change in the rows above, and every waterfall
row (`lv_obj_invalidate` adds the object's 5 px ext draw size), touched
them; the label class also adds font height / 4 (3 px) of its own. Then
LVGL's own refresh work ~4.4 ms, the per-column `powf`/`log10f` of the
average ~1.9 ms, the panorama draw 2.0 ms, the SPI flush ~1 ms. Changed:
- The graph ends at the top of the highest value tag; the tags sit on the
  background below it, square, with no ext draw size; the waterfall
  invalidates exactly its rows. Tag cost per complete update 11.6 → 0.4 ms.
  Square corners alone: ~0.62 → ~0.55 ms per tag draw.
- The average line is a falling peak in level codes (a higher value sets it,
  else −0.5 dB per recompute; a table gives the row) instead of the web UI's
  linear-power average: no float maths. It falls per spectrum, so its speed
  follows the spectrum rate: ~6 dB/s at the default (~12 spectra per LO per
  second), ~24 dB/s at `SPEC 1`.
- Only the columns of segments with a new spectrum are visited (both the
  column loop and the rectangle building; all 320 after a layout).
Result: default `SPEC 4 256` ~31 → ~13.7 ms per complete update (UI core
~39 → ~17 %); `SPEC 1 96` ~23.3 → ~10.4 ms (99 → ~49 %, all ~47 complete
updates/s the C5 sends shown). What is left at `SPEC 1 96` is mostly LVGL's
refresh work (~6 ms) and the flush (~1.1 ms). The same sweep of the C5's
settings on this display: `SPEC 2 96` doubles the spectra (98/s, ~24.5
complete updates/s) at the same rotation rate and link load; `SPEC 1` and
smaller FFTs hit the display's UI (before this change) or the 921600-baud
link (FFT 256: drops). On the single-C5 RaceFPV board the scanner and UI
share one core: SPEC 1 cut its rotations from 27.7 to 18.9/s.

**Display: power meter mode's update cost (2026-12-14).** CYD with a C5
(R1–R8, the power meter scan): the C5 sends 255 METRICS frames/s, 31.8
readings per channel per second (3.89 ms hops), ~16 in the 0.5 s average;
the screen updates 4 times a second by design (`POWER_PERIOD_MS`). Measured
with all 8 values changing (no VTX at hand: a measuring build showed the
noise as a reading): ~61 ms per update. `power_read` 13.1 ms (~256 `pow`
in double, software on the ESP32), `lv_obj_align_to` for the unit after a
changed value 12.7 ms (it updates the screen's layout, ~1.6 ms each),
formatting and texts ~5.5 ms, LVGL's redraw ~29 ms. With `power_read` in
single precision (1.35 ms) and the unit right-aligned instead (under the
dBm), the layout moved into the refresh (~11 ms: the labels size
themselves to their text), ~45–48 ms in all. Fixed-size labels removed it
(0.01 ms) but redrew more: a 28 pt label's ext draw size (7 px) reached the
name row and the merged area redrew the names. Without it: ~33.5 ms (5.3
`power_update`, ~28 redraw: ~0.5 ms per label of text, 2.2 the cards, the
rest LVGL and the SPI flush).

**Web UI: installed app failed to start offline (2026-12-14).** The phone
(Android 17, Chrome 159, WebAPK with scope and start URL `/widscan58/`)
showed "This site can't be reached" with no network. Over adb and Chrome
remote debugging: our worker was registered and active, but the
capnbry.github.io origin held a single cache, `fnb48-v3`. Cache storage
belongs to the origin, not the worker's scope, and fnb48-web's worker
(`capnbry.github.io/fnb48-web/`) deleted every cache but its own when it
activated. Ours then had no `index.html`, and online loads never put it
back (only `…-rt` assets), so the app stayed uncached until our next deploy.
Reproduced headless with both apps on one origin. Fixed in both:
fnb48-web deletes only `fnb48-` caches, and our worker refills `FILES`
after an online page load that finds `index.html` missing (`refill()`).
Also seen: manifest `"id": "./"` resolves against the origin of the start
URL, not the manifest, so the app's id was `https://capnbry.github.io/`,
the whole origin. Now `"/widscan58/"` (fnb48-web `"/fnb48-web/"`, the same
as its default), checked with `Page.getAppId`. Installed copies with the old
id are a different app to Chrome: reinstall them.

**NM-CYD-C5: full-screen redraw (2026-12-17).** `cydshot.py bench` on the
monitor page with the scanner running: 118–128 ms (~8 fps) at 40 MHz. With
the UI task raised above the scanner for the bench (a temporary build, not
kept): 61 ms. The UI and scan tasks are both priority 4 on the C5's single
core, so the redraw gets every other tick, and each flush wait costs a whole
tick slice. A stand-alone LVGL 8.3 bench on the same board (ST7789 init and
pins as `lcd_st7789.c`, a screen of 26 labels and 8 bars, 30 frames each):
the bus moves a full frame in 31.0–32.5 ms at 40 MHz (wire 30.7) and
15.7–17.1 at 80, so the bus is not the limit; LVGL's rendering alone (flush
returning at once) took 38 ms with 12-row buffers (the board's
`LV_BUF_ROWS`), 24 with 40 rows and 21 with 80, about 1 ms per chunk spent
going over the object tree again. LVGL's heap internal instead of PSRAM:
~8 % faster. `LV_ATTRIBUTE_FAST_MEM_USE_IRAM`: 38 → 28 ms at 12 rows (the
display image keeps it off for the scanner's IRAM). Draw buffers in PSRAM
(DMA-capable on the C5): rendering ~2x slower (60 ms at 12 rows, 41 at
240), no gain. A busy task at the same priority doubled the 12-row case
(44 → 89 ms with the bus), which matches the real board.

**NM-CYD-C5: `SPEC 1 96` against the display's `SPEC 2 96` (2026-12-17).**
`nmcyd` image, monitor mode R1–R8 (4 LOs), the console's `main:` line over
14 s (7 windows of 2 s, the first after boot left out), `host.c`'s SPEC
changed for the run only. `SPEC 2 96`: panorama updates ~53 /s, complete
full-band updates (waterfall rows) ~13.7 /s, refresh ~4.0 ms per UI loop,
panel ~780 KB/s. `SPEC 1 96`: ~67 /s and ~20.4 /s (+49 %), refresh ~5.4 ms,
panel ~1140 KB/s; the link's frame count unchanged (~195 /s). Rotations
measured later the same day (a counter in the rotation hook): ~26 /s at
`SPEC 1 96`, against 34.4 at `SPEC 2` (2026-12-16). Waterfall rows are not
the rotation rate: `SPEC 1` does not send a spectrum every hop (after each
cycle of spectra the countdown adds a hop, `finish_hop`, so 4 spectra per 5
hops with 4 LOs), and `pano_update` adds a row per `nseg` new spectra and
drops the remainder.

**NM-CYD-C5: UI passes between the scan's rotations (2026-12-17).** The
scanner calls an optional rotation hook (`scanner_set_rotation_hook`,
widscan58.h) at the end of each rotation; the display's local backend
(`hostlink_local.c`) blocks the scan there while the UI task makes one pass
(`hostlink_ui_next` instead of the 8 ms `vTaskDelayUntil`). Monitor mode
R1–R8 (4 LOs), `SPEC 1 96`, temporary counters in the hook: 28.2–28.9
rotations/s with a UI pass after every one, the pause ~16.6 ms (update
~1.7 ms, refresh ~14 ms, ~41 KB a pass to the panel at 40 MHz, ~8.4 ms of
wire); the scan's own part of a rotation ~18 ms (~4.6 ms a hop, against
6.9 ms interleaved with the UI). The same image with the hook returning at
once: 25.5–26.4 rotations/s, 68–77 UI passes/s. So +10 % rotations, and each
pass draws a whole rotation; the UI pass is now the larger cost.
Then `SPEC 1` made a spectrum every hop (`finish_hop`: the extra hop after
a cycle only when the cycle is shorter than the plan, i.e. N shares a
factor with the LO count): 24.3–24.8 rotations/s, each a complete
full-band update (waterfall rows the same 24.4–24.7 /s, against ~13.7 at
`SPEC 2` interleaved), the pause ~22 ms (update ~2.15 ms, refresh ~19.3 ms,
~58 KB a pass to the panel), the scan's part of a rotation ~19 ms. The UI
pass is now ~54 % of the core.

Input turns while touched (same day): the hook runs after every hop
(`scanner_set_hop_hook(bool rotation_end)`); while a press is in progress
the UI also gets an input-only turn at the first hop's end ≥8 ms after the
scan went on. Idle (no press): 24.2–24.5 rotations/s, no input turns, the
same as before. Power meter mode (8 LOs, 29.1 rotations/s), each injected
30 px drag (11 points, `cydshot.py drag`): ~9 input turns, 29.0 rotations/s
during the drags; the pause time per second rose ~5 ms over 4.5 input turns,
so ~1 ms per turn including LVGL's press handling (estimated from the
averages).

**NM-CYD-C5 lap timer mode with the UI between hops (2026-12-17).** 8
seats, the display polling every 50 ms, temporary counters in the hop hook
(rotation rate and the gap between rotation ends, 2 s windows). With the
pause: 338–348 full sweeps/s, ~103 UI passes/s pausing ~2.7 ms each, but
every lap screen update (one per poll, ~14 ms of refresh) holds the scan:
~20 gaps/s over 10 ms, the longest 17–19 ms. The same image with the hook
returning at once (`-DTEMP_NOGATE=1`): 354–368 sweeps/s, longest gap
5.6–7.5 ms, none over 10 ms (the UI's refresh spread across hops by the
tick). Lap polls 1 ms, 20 /s either way.
Then the pause only in monitor mode (`hostlink_ui_next(loop_ms, sync,
input)`, sync = monitor mode set up): lap timer mode 359–370 sweeps/s,
~95–102 UI passes/s, longest gap 5.6–6.5 ms, none over 10 ms; monitor mode
on the same image 23.1–23.8 rotations/s with a pass after each (~23–24 ms).

**Stand-alone C5 with the hop hook and the `SPEC` cycle change
(2026-12-17).** XIAO C5, `esp32c5` build (no hook set), monitor mode R1–R8
at defaults: 60.7 rotations/s, hop 4.08 ms (DSP 3.72), as before. Spectra
per LO over 3 s, 4 LOs: `SPEC 4` 12.0–12.3 /s each (0.80 per rotation, LOs
in turn), `SPEC 2` 24.0–24.3 /s each (1.61 per rotation), `SPEC 1`
59.0–59.3 /s each, 4.01 per rotation at 58.9 rotations/s (every hop).
Lap timer mode not checked (`rh_check.py` needs gevent, not installed).
