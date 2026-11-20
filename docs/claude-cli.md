# Device command reference

The firmware's text commands, one per line. Send them with
`tools/widscan58cli.py cmd …` or the web UI's Protocol console. Overview in
[../CLAUDE.md](../CLAUDE.md); host tools in [claude-tools.md](claude-tools.md);
the user-facing CLI guide is [cli-python.md](cli-python.md).

In monitor mode every command works. In lap timer mode only these do (the
rest answer `ERR rh_mode`): `PROTOCOL…`, `INFO`, `CONFIG?`, `CONFIG SAVE`,
`CONFIG RESET`, `METRICS RSSI|SNR|?`, `GAIN …`, `FFT`, `FILTER`, `IQCORR`,
`MODE GROUP|SINGLE`, `LEVELFILTER …`, `PLATEAU…`, `RECAL`, `THROTTLE`,
`PHYIDLE…`, `GPIO…` and `SCAN STOP` (`rh_allowed`, `commands.c`). There, a
command line must start with `A`–`P`, `S` or `T`.

## Identity and status

| Command | Purpose |
|---|---|
| `INFO` | `widscan58\|<target>\|<proto>\|<version>\|<commit time>\|<PHY version>` ([claude-firmware.md](claude-firmware.md)) |
| `STATUS?` | Full configuration as JSON, including `rawiq_max`, `link`, `idle`, `wake_us`, `tskip`, `throttle_hz`, `ema_ms`/`clear_ms`, `level_filter`, `plateau`, `phy_idle`/`phy_idle_min_us`, `running` |
| `CONFIG?` | `STATUS?` under another name (`CONFIG {…}`), allowed in lap timer mode |
| `PROFILE?` | Band profile and active channel plan |
| `TIMING?` | DSP time breakdown |
| `SPURS?` | Masked board spurs |
| `BOOTLOADER` | Reboot into the ROM's download mode. Works over the C5's host UART; over USB it left the board unresponsive in testing |
| `REBOOT` | Restart (USB stays connected). Comes back silent in lap timer mode; the web UI notices the missing telemetry and switches back to monitor mode |

## Channel plan and scanning

| Command | Purpose |
|---|---|
| `CHANNELS <name>=<MHz> …` | Up to 8 channels by their 5.8 GHz frequency, e.g. `CHANNELS R1=5658 A8=5725`. Ids follow the order given; all are enabled. C5: 5345–5945 MHz. S3: mapped into its scaled band (no room for band L). On the C5, one channel in 2400–2500 MHz, alone, scans the real 2.4 GHz band ([claude-rf.md](claude-rf.md)); `ERR channels` otherwise |
| `CHANNELS DEFAULT` | The profile's default plan |
| `ENABLE <mask>` | Which channels are scanned |
| `MODE GROUP\|SINGLE` | `GROUP` (default): channels within 40 MHz under one LO, kept clear of every channel center where it can. `SINGLE`: one LO per channel |
| `SCAN START\|STOP` | `STOP` also puts the C5 in idle at once. In lap timer mode `STOP` acts as the host timeout (the next RotorHazard command restarts the scan); `START` is monitor mode only |
| `THROTTLE <hz>` | Rotation rate cap, 10–100000 or 0 (none); default 1050. Each mode keeps its own; not saved by `CONFIG SAVE` |

## Radio

| Command | Purpose |
|---|---|
| `GAIN MANUAL <idx>\|HARDWARE` | RX gain (default manual 45) |
| `FILTER <code>\|AUTO` | Analog filter; does not change the C5's ADC rate |
| `RATE <code>` | Sample rate. S3: 0/1/2 = 80/40/16 MS/s. C5: 0–5 = 80/40/20/10/8/4 MS/s |
| `IQCORR 0\|1` | Digital IQ imbalance correction before the FFT (default 1) |
| `RECAL` | Recalibrate; clears the cal cache |
| `RECALMODE ONCE\|EVERY\|CACHE` | `CACHE` (C5 default) calibrates each LO once and restores it later; on the S3 it behaves like `EVERY` |
| `SETTLE <us>` | LO settle time (default 100), overlapped with the DSP |
| `TUNESKIP <mask>` | Bit 0: PLL-only retune between full tunes; bit 1: skip the RX path re-apply; bit 2: skip the gain re-apply (wrong on the C5: +27 dB). S3 default 7, C5 default 3; `TUNESKIP 0` runs the C5's full channel setup every hop. Set from the UI's Scanner controls |
| `PHYIDLE <depth> [min_us]`, `PHYIDLE?` | Debug, C5 (default 0, nothing): power the radio down while the throttle waits, for waits of at least `min_us` that fit the wake-up. 1: RX path (saves nothing); 2: RF, full channel setup on wake (~0.6 ms); 3: also the modem clocks; 4: as 3 with a PLL-only retune (~0.38 ms; −12 mA at 1100 /s, one LO). The first power-down raises the gain ~1–2.4 dB until a reboot. `PHYIDLE?` reports and resets the counts and times |
| `REGWATCH 0\|1` | Debug, C5: read three modem register blocks (0x600a0000, 0x600a0800: 64 words each; 0x600a7000: 256, with the gain register) right before and after each capture, learn the bits that change by themselves for 5 s, then print `REGDIFF t=<ms> lo=<MHz> w\|x n=<count> <addr>:<old>><new> …` for other changes (`w`: during the capture, `x`: since the same LO's previous capture; 8 LOs, 2000 lines per enable). ~17 KB of heap, kept once used; off, no measurable cost |

## DSP and measurements

| Command | Purpose |
|---|---|
| `FFTTYPE R2\|R4\|S16\|S16R`, `FFTTYPE?` | FFT implementation. Default S16R (rounded 16-bit: esp-sdr's SIMD radix-2 on the S3, a radix-4 kernel elsewhere). R4 is exact float, best for step-on/IMD measurement. On the C5 float FFTs take ~68 ms/hop (no FPU) |
| `FFT <n>` | FFT size from 64 (S3 up to 2048, C5 up to 1024). Sets the capture to 4 × the size, averaged as 4 Welch segments, in both modes. The web UI offers 64–1024 |
| `CAPN <samples>`, `SEGMENTS <n>` | Monitor mode debug overrides of capture length (from 256) and Welch segments; the next `FFT` resets them. Lap timer mode refuses `CAPN` |
| `METRICS FULL\|RSSI\|SNR`, `METRICS?` | `FULL` (default): everything, `METRICS` frames. `RSSI`: only the RSSI-window power; `SNR`: that plus noise floor and SNR. Both send compact `LEVELS` frames of byte codes (integer math, for lap timing) and do not mask board spurs |
| `EMA <rssi_ms> <clear_ms>` | `METRICS FULL` smoothing time constants, 1–60000 ms (default 100 and 2000): smoothed RSSI and the clear-channel floor (RSSI averaged only while the channel is empty), each update weighted 1 − exp(−dt/τ) by the time since that channel's last one. Not used by `METRICS RSSI\|SNR` or lap timer mode |
| `AVG <shift>` | Averaging of the reported most-occupied frequency, center and 99 % OBW: weight 2^-shift per hop, 4–8 (default 7: about 2.3 s at 56 hops/s) |
| `SPEC <every_n_hops> <bins> <span_hz> MAX\|MEAN` | Display spectrum rate and resolution (default `SPEC 4 256 <usable span> MAX`: span 40000000 on the C5, 11300000 on the S3). Spectra are N hops apart, N+1 each time the LO sequence would repeat, so they cycle through all LOs |
| `WIN <rssi_hz> <search_hz>` | Per-channel half-widths around the channel center: the RSSI window and the wider search window (peak and center), `search_hz` ≥ `rssi_hz`, at most 20000000. Debug; the profile sets them Power meter mode sets `WIN 15000000 15000000` |
| `RAWIQ <lo_kHz> <samples> [rate]` | One raw I/Q snapshot (8-bit, auto-scaled) as consecutive 1024-sample `RAWIQ` frames (header: total `n` and this chunk's `offset`). At most `rawiq_max` samples (16380 on both targets). On the C5 `lo_kHz` must be a multiple of 1000 |
| `FFTEVAL SYNTH <noise×100> <tone_dBFS×10> <reps>` | Compare all FFT types on synthetic samples against float R4 (R2 for sizes that are not a power of 4) |
| `FFTEVAL LIVE <lo_kHz> <reps>` | The same on live samples. A type that cannot load says `FFTEVAL … <type> ERR <error>` |

## Protocol and lap timer mode

| Command | Purpose |
|---|---|
| `PROTOCOL MONITOR\|RH`, `PROTOCOL?` | Host protocol. Each mode keeps its own scan settings; every `PROTOCOL MONITOR` applies `METRICS FULL`, every `PROTOCOL RH` (also a probe takeover, and boot) applies the saved lap timer defaults |
| `CONFIG SAVE` | Lap timer mode only (`ERR rh_only` otherwise): save gain, `FFT`, `METRICS RSSI\|SNR`, `MODE` and `LEVELFILTER` to NVS as the lap timer defaults. Built-in defaults: `FFT 64`, `METRICS RSSI`, `MODE GROUP`, `GAIN MANUAL 45`, `LEVELFILTER MEDIAN` |
| `CONFIG RESET` | Lap timer mode only: erase the saved defaults and apply the built-in ones |
| `LEVELFILTER MEDIAN\|EMA`, `LEVELFILTER?` | Lap timer mode only (the query works in both): the seats' level filter ([claude-laptimer.md](claude-laptimer.md)). A change resets the seats' levels |
| `PLATEAU <codes>`, `PLATEAU?` | Debug, both modes: pass plateau tolerance, 0–31 level codes (default 2, 0.5 dB). Not saved by `CONFIG SAVE`; kept across mode switches until a restart. A change mid-crossing restarts that crossing's plateau from its peak |

Never send `CONFIG SAVE` or `CONFIG RESET` while testing: they change the
user's saved defaults.

## GPIO

| Command | Purpose |
|---|---|
| `GPIO <n> NONE\|LOW\|HIGH\|TX\|RX\|LED\|WS2812` | Drive the pin at once (`NONE`: back to the reset state, pull-up on). `TX`, `RX`, `LED` and `WS2812` move that role to the pin; the pin that had it goes back to `NONE` |
| `GPIO SAVE` | Make the settings in effect the boot ones (NVS) |
| `GPIO RESET` | The built-in settings at once (no outputs or LEDs, UART on its default pins), every key erased |
| `GPIO?` | `GPIO {"count":N,"active":"…","saved":"…"}`, one character per GPIO: `-` unused, `L`, `H`, `T`/`R` the UART's TX/RX, `D` the LED, `W` the WS2812, `x` not available (USB, flash pins IDF reserves) |

Works in both modes. Storage and pin details in
[claude-firmware.md](claude-firmware.md).
