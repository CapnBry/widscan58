# Performance (measured)

Hop times, update rates, the rotation throttle and current draw. Overview in
[../CLAUDE.md](../CLAUDE.md); the FFT accuracy findings are in claude-log.md
(Status), full tables in its git history.

## ESP32-C5

All 8 channels (4 pair LOs), 4096 samples at 80 MS/s, 4 × 1024-point Welch:

| FFT | Hop | Updates per channel |
|---|---:|---:|
| S16R (default) | ~4.0 ms (tune 0.23, DSP 3.65) | ~60 /s |
| S16 | ~6.4 ms (DSP 5.6) | ~39 /s |
| R4 / R2 (soft float, no FPU) | ~65 / ~67 ms | ~3.8 / ~3.7 /s |
| S16R, `FFT 256` (4 × 256-point, 312.5 kHz bins) | ~2.1 ms (DSP 1.2) | ~122 /s |
| S16, `FFT 256` | ~2.35 ms (DSP 1.6) | ~106 /s |
| S16R, `FFT 128`, `CAPN 512` (4 × 128-point, 625 kHz bins), `SPEC 0` | ~1.69 ms (DSP 0.90) | ~143 /s |
| the same, `METRICS SNR` | ~0.73 ms (tune 0.23, DSP 0.47) | ~318 /s |
| the same, `METRICS RSSI` | ~0.71 ms (tune 0.23, DSP 0.45) | ~332 /s |
| `METRICS RSSI`, `FFT 128`, `SEGMENTS 2`, `CAPN 256` | ~0.96 ms (DSP 0.35) | ~248 /s |
| `METRICS RSSI`, `FFT 64`, `CAPN 256` (4 × 64-point, 1.25 MHz bins) | ~0.51 ms (tune 0.23, DSP 0.25) | ~464 /s |
| `METRICS RSSI`, `FFT 64`, `SEGMENTS 8`, `CAPN 512` | ~1.04 ms (DSP 0.45) | ~227 /s |

- The default row, the `METRICS SNR|RSSI` rows and the `FFT 64` row are from
  2026-10-13, with the PLL-only retune (`TUNESKIP 3`) and the scan loop in
  IRAM. The others are older, with a full channel setup every hop (tune
  ~0.5–0.7 ms) and the scan loop in flash.
- The tune includes the per-LO calibration cache restore (`RECALMODE CACHE`).
  DSP is most of the hop.
- Each hop tunes the next hop's LO right after its capture, so the settle
  time (`SETTLE`, 100 µs) runs during the DSP; the capture only waits for what
  is left of it (none below ~350 µs at `FFT 64`).
- The DSP includes `IQCORR` (on by default): ~0.17 ms per hop at 1024 points,
  ~0.07 ms at 256, ~0.04 ms at 4 × 128. The R4/R2 rows predate it.
- With `METRICS RSSI|SNR` the per-channel work drops from ~0.27–0.4 ms to
  ~0.035 / ~0.05 ms per hop, and the tune measures ~0.15 ms shorter (not yet
  explained; the frames are much smaller).
- 2.4 GHz band: ~130 rotations/s at the default FFT.
- Lap timer mode defaults (`FFT 64`, `METRICS RSSI`, no spectrum): R1–R6
  ~1.5 ms between updates of a seat (~660 /s); R1–R8 ~1.96 ms (~510 /s).

### Rotation throttle

Rotations (each enabled channel once) are capped at 1050 /s (`THROTTLE`;
`MAX_ROTATION_HZ`, `scanner.c`). A rotation that ends early waits for its
952 µs slot, blocking on a timer (the CPU idles) when at least 100 µs are
left, so a single LO at `FFT 64` (~0.28 ms hops) reads 1050 /s. The hop times
in the frames and telemetry leave the wait out.

### Current

USB current at 5.23 V, lap timer mode, one seat (2026-10-17, cap at 1100 /s):

| State | mA |
|---|---:|
| Unthrottled (~3500 /s) | 99.4 |
| Throttled | 93.5 |
| Throttled, CPU clock gated in WFI | 93.3 |
| Scan stopped (before idle mode) | 90.4 |
| `PHYIDLE 4` at 1100 /s | 80.5 |
| Idle mode (scan stopped, radio off, CPU on the crystal) | 13.7–14.4 |

The rest is the radio and board, not the CPU (claude-log.md, "Rotation throttle and
radio power-down"). Measure current with the meter's energy counter, not its
4 Hz samples, which alias with the throttle's on/off cycle.

## ESP32-S3

| Setup | Updates per channel |
|---|---:|
| All 8 channels (4 pair LOs), S16R FFT (default) | ~64 /s |
| All 8 channels, R4 FFT | ~57 /s |
| One channel, or one neighbouring pair (1 LO: the tune is skipped) | ~445 /s (S16R), ~344 /s (R4) |

- A hop with 4 LOs: about 0.83 ms tune (median; bursty long tunes add
  ~15 %), 0.17 ms capture (4096 samples at 40 MS/s), about 2.2 ms DSP with
  S16R.
- The display spectrum is sent every 4th hop by default (`SPEC`), one hop
  later each time the LOs would repeat: every 5th hop with 4 LOs.
