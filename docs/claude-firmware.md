# Firmware internals

Developer notes for `firmware/`: build system, partition table, design (tasks, LO planner,
calibration cache, DSP, frames), memory layout, boot and
protocol switching, idle, host UART, GPIO and status LEDs. Overview in
[../CLAUDE.md](../CLAUDE.md). Flashing is in [claude-flashing.md](claude-flashing.md),
the radio in [claude-rf.md](claude-rf.md), the command set in
[claude-cli.md](claude-cli.md).

## Build

```sh
cd firmware
pio run -e esp32c5                # build
pio run -e esp32c5 -t upload      # ESP32-C5 (XIAO), native USB port
pio run -e esp32s3 -t upload      # ESP32-S3; esptool resets via USB (usb-reset)
pio test -e native                # host tests (FFT, metrics, lap detection)
```

PlatformIO + ESP-IDF 5.5.5 through pioarduino 55.03.312-1, which expects
PlatformIO Core 6.2.x. `src/radio/` is the only target-specific code
(`radio_c5.c`, `radio_s3.c`).

Each target has one band profile, fixed at build time (`profile.c`):
`s3-race24` on the S3, `c5-race` on the C5. `PROFILE?` reports it with the
active channel plan.

### Platform version and the private PHY ABI

The firmware calls private PHY functions, which must stay identical across
IDF versions. Before changing the platform version, run:

```sh
tools/check_phy_abi.sh esp32s3 25fe69f946311abdaf9ad56591f25fedbc20ac98 <new-idf-tag>
tools/check_phy_abi.sh esp32c5 25fe69f946311abdaf9ad56591f25fedbc20ac98 <new-idf-tag>
```

Both targets pass against IDF 5.5.5.

### Slim build

`firmware/CMakeLists.txt` sets `COMPONENTS` to our component (`src`) and
PlatformIO's `__pio_env`, so only the IDF components that `src` requires
(and their dependencies) are built: 47 of 108 on the C5, a clean build in
~18 s. A new IDF API needs its component added to `WIDSCAN58_REQUIRES` in
`src/widscan58.cmake` (the scanner's build recipe, also used by `display/`),
or to `src/CMakeLists.txt`'s `REQUIRES` when only `main.c` or the serial link
(`proto/link_serial.c`) use it.

- Without Bluetooth and 802.15.4 in the build, Wi-Fi coexistence is off.
- `sdkconfig.defaults` drops SoftAP, WPA3-SAE and OWE (~145 KB of flash): the
  Wi-Fi driver only runs in `WIFI_MODE_NULL` to bring up the PHY.
- lwIP stays: IDF 5.5 can't build Wi-Fi without it (`esp_err_to_name.c`).
- Turning off Wi-Fi enterprise support adds files: wpa_supplicant then builds
  its own TLS instead of using mbedTLS. Leave it on.

### Partition table (`partitions.csv`, both targets, 4 MB)

| Name | Type | Offset | Size | Use |
|---|---|---|---|---|
| nvs | nvs | 0x9000 | 24 KB | settings (namespace `widscan58`) |
| otadata | ota | 0xf000 | 8 KB | which slot boots |
| diag | data 0x40 | 0x11000 | 60 KB | reserved: crash record, boot log |
| ota_0 | app | 0x20000 | 1.5 MB | serial flashes go here |
| ota_1 | app | 0x1a0000 | 1.5 MB | second slot for field updates |
| storage | data 0x41 | 0x320000 | 896 KB | reserved, raw (no filesystem) |

Built for field updates over USB or the host UART (not implemented yet; the
design is in claude-log.md, "Partition table for OTA"). nvs has the same offset and size as the
old factory-app table, so moving a board to this table keeps its settings.
diag may hold bytes of the old app: anything stored there needs a magic and
CRC. Every serial flash (`tools/flash.sh`, `tools/displayflash.py`, the web
flasher's manifest from `tools/pages_firmware.py`) writes
`ota_data_initial.bin` at 0xf000 as well, with offsets from the build's
`flasher_args.json`: a board running from ota_1 would otherwise keep booting
it. Rollback (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`) is off; turning it on
later means a USB reflash of the bootloader. The table itself costs no static
RAM (144 B free below the RF dump bank before and after).

### Firmware version

`INFO` (and RotorHazard's firmware version) reports `PROJECT_VER`, the
`git describe --tags --always --dirty` that `firmware/CMakeLists.txt` takes at
CMake configure time, and HEAD's commit time (`git log -1 --format=%cI`,
taken at the same time; only `commands.c` sees it).

PlatformIO only reconfigures when `CMakeLists.txt` or `sdkconfig*` change, so
incremental builds used to keep an old hash. `firmware/version_check.py` (a
pre-build script) forces a reconfigure when `git describe` differs from the
build's `project_description.json`: ~7 s on the C5 after each commit or
clean/dirty change (only `esp_app_format` and `commands.c` recompile).

`INFO` format, fields separated by `|`:
`widscan58|<target>|<proto>|<version>|<commit time>|<PHY version>`. The PHY
version has spaces; the date at its end belongs to the PHY library
(`radio_phy_version()`), not to our build.

## Design

Band-specific values all come from the band profile ([claude-rf.md](claude-rf.md),
"Band profiles"); the code below works in Hz from it.

### Tasks

- `scan` (`scanner.c`, core 0): plan → tune → capture → DSP → frames into the
  output queue. It never blocks on USB. An image that shares the core with
  it sets a hop hook (`scanner_set_hop_hook`, `widscan58.h`), called after
  each hop (with whether it ended a rotation), which may block the scan
  there: `display/`'s C5 boards run their UI passes in it
  ([../display/CLAUDE.md](../display/CLAUDE.md)). The firmware sets none.
- `link` (`link.c`): drains the 16 KB output queue to the transport
  (`link_serial.c`: whichever port is active). A frame that doesn't fit (with headroom for higher-priority ones)
  is dropped and counted (`drops` in telemetry); with no host streaming,
  nothing is queued.
- `cmd` (`commands.c`): parses command lines and RotorHazard requests. Config
  changes reach the scanner (`scanner_set_config`) and apply at the next hop
  boundary.

The capture bank is off-limits to all other code (`sram_guard.ld` plus a
reserved region).

### LO planner (`planner.c`)

- **`MODE GROUP` (default):** one LO covers every channel within the
  profile's `hop_max_span_khz` (40 MHz on the C5). Raceband pairs: the LO sits
  halfway, the DC spike lands in the gap, 8 channels take 4 hops. Bands A, B
  and F (19–20 MHz spacing) put three channels on one LO (3 hops); E takes 4.
  Three channels evenly over 40 MHz leave no gap within reach, so the LO sits
  1 MHz off the middle channel and the outer ones' ±5 MHz RSSI windows reach
  25 MHz, past the ±24 MHz passband (`CHF_EDGE`).
- **`MODE SINGLE`:** LO = channel center + `single_lo_offset_khz`.
- **Algorithm:** sort the enabled channels by frequency and group them
  greedily from the lowest (minimum hops for fixed-width windows). For each
  group, try an LO in the middle of every gap, at the single-mode offset
  outside either end, and at both ends of the allowed range; keep those with
  every channel within max(span/2, single offset); pick the one farthest from
  the nearest channel center, counting at most the single offset (ties: the
  smallest farthest offset). Output: LOs with `(channel_id, offset_hz)` lists.
- The C5 rounds LOs to whole MHz and keeps the actual per-channel offsets; the
  S3 tunes in kHz.
- The 2.4 GHz plan on the C5 is fixed (two LOs, no channels): claude-rf.md.

### Calibration cache (`RECALMODE CACHE`, C5)

Each LO is calibrated once (full `rx_recalibrate` + tune) and its calibration
snapshot (the `phy_param` calibration areas plus the gain table) restored on
later visits, so a hop is a PLL-only retune plus a restore (~0.23 ms). The
PHY's own tracking covers temperature drift: when it recalibrates (≥ 30 units
of temperature change), the next tune clears the cache and recalibrates. Tunes
run under the PHY lock. On the S3 `CACHE` behaves like `EVERY`: its snapshot
layout is uninvestigated. Image rejection the PHY's IQ calibration leaves is
fixed up digitally (below).

### Per-hop DSP (`psd.c`, `metrics.c`)

1. Snapshot capture (C5: 4096 samples at 80 MS/s by default).
2. Saturation count (|I| or |Q| near full scale; `CHF_SATURATED`).
3. Per-segment mean removal (DC/LO leakage), digital IQ imbalance correction
   (`IQCORR`: I/Q gain ratio and correlation per capture, Q rebuilt orthogonal
   to I; image rejection from the PHY's 20–40 dB to 50+ dB, which pair mode
   needs, since a channel at −19 MHz images 1 MHz from its partner at +18),
   Hann window, optional conjugate.
4. Welch PSD: `SEGMENTS` FFTs (S16R, the only FFT: rounded 16-bit with
   block-floating-point input), linear accumulation. DC bins
   are excluded from the metrics (`CHF_DC_IN_SEARCH`), board spurs masked
   (`CHF_SPUR`).
5. Noise floor: 20th percentile of the valid bins (`FLOOR_PERCENTILE`),
   bias-corrected for the segment count.
6. Per channel (`METRICS FULL`):
   - **RSSI:** power over ±`rssi_hz`, dBFS; also smoothed (`EMA`).
   - **Noise and SNR** in the RSSI window; `CHF_SIGNAL` above the threshold.
   - **Clear-channel floor:** RSSI averaged only while the channel is empty.
   - **Peak:** the strongest bin in ±`search_hz` this hop.
   - **Most occupied frequency, center, 99 % OBW:** time-averaged
     (`metrics_avg_t`), because one 51 µs snapshot is shorter than a video line
     and catches the FM carrier at the picture level or the sync tip. Each
     SIGNAL hop's power more than 6 dB above the floor is normalised and
     binned into 64 bins across the search window, then averaged with weight
     2^-shift (`AVG`). Most occupied = the largest averaged bin
     (interpolated); center = the same average of each hop's power-weighted
     centroid; OBW = the band holding 99 % of the averaged excess. Without
     SIGNAL hops the average decays, and below 1/8 of its full level (~2.1 ×
     2^shift hops) the channel reports no center (`CHF_NO_CENTROID`).
   - `METRICS RSSI|SNR` compute only the RSSI (and SNR) in integer math, as
     0.25 dB level codes, for lap timing.
7. Display spectrum (`SPEC`): the usable span max- or mean-pooled to N bins,
   0.5 dB codes.

### Frames (`include/frames.h`)

Host → device: ASCII lines, each answered `OK …` or `ERR <reason>`.
Device → host: text replies (starting with an ASCII letter) and binary frames
`0xA5 'R' type version | u16 len | payload | u32 crc32`, little-endian. The
parser resynchronises on the magic and the CRC.

| Frame | Contents |
|---|---|
| `METRICS` (per hop, `METRICS FULL`) | seq, t_ms, LO, tune/capture/DSP µs, saturation, floor and DC (cdB), gain, hop index/count, then per channel: id, flags, RSSI, smoothed RSSI, floor, SNR, clear floor, peak (cdB), most-occupied and center offsets (Hz), OBW edges (kHz) |
| `LEVELS` (per hop, `METRICS RSSI\|SNR`) | seq, t_ms, LO, timing, saturation, gain, hop index/count, mode, per-bin floor (spectrum code, SNR mode only), then per channel: id, flags, RSSI level code, SNR (dB × 4) |
| `SPECTRUM` | seq, LO, first-bin offset, bin Hz, n, detector, u8 codes (dBFS = code / 2 − 127.5) |
| `TELEMETRY` (~4 Hz) | rotations, rotation rate, hop/tune/capture/DSP avg and max, queue fill, free heap, drops, capture errors, running |
| `RAWIQ` | LO, rate, n, offset, conjugated, shift, signed 8-bit I/Q: one 1024-sample chunk per frame, in order |
| `LOG` | level + text |

`frames.h` is authoritative; `web/src/proto/frames.ts` and
`tools/widscan58cli.py` mirror it, and it static-asserts the sizes they
hard-code (metrics header 34 bytes, channel record 26, levels header 32, level
record 4, telemetry 59). The stream makes no compatibility promise across
firmware versions: change all three together; old recordings stop replaying.

## Memory on the C5: IRAM and static RAM

**The scan loop is in IRAM.** The code each hop runs is in IRAM, so the hop
time no longer depends on code placement; from flash it moved by up to ~10 %
with unrelated changes (flash cache misses; claude-log.md, Status). Ours is marked
`IRAM_ATTR` in the sources; the libm helpers and the PLL-only tune's PHY
functions are placed by `src/radio/c5/hot_iram.lf`. Mark any new hot-path
function too.

PlatformIO does not regenerate `sections.ld` when a `.lf` file changes:
delete `.pio/build/esp32c5/sections.ld` after editing one.

**Static RAM below the RF dump bank (0x40820000) is down to ~2.5 KB**
(2,576 B, 2026-12-17). A new static variable or IRAM function can fail the link with
"RF dump bank overlaps BSS" (`sram_guard.ld`). Where things live instead:

- Scanner state and the command reply buffer: heap.
- The dump bank's lower half (0x40820000–0x40830000; captures write only
  the upper half), from the bottom: the DSP area (`radio_dsp_region`,
  22,768 B: all of psd's buffers, `PSD_REGION_BYTES`, then the scanner's
  `scan_bank_t` (`sp->bank`): scratch, channel states, spectrum codes, plan, IQ
  correction state, the `metrics_log2_dev` and `log2_frac` tables; the hop's
  fields first, since RISC-V reaches only 2 KB from a base and every use of a
  field past that costs IRAM), the gain
  tables (6,176 B) and cal cache (5,632 B) from `RADIO_RAM` (`radio_c5.c`),
  then 30.2 KiB free. Only the scanner task
  may use it: from the ownership switch until the capture hands the bank
  back, CPU reads anywhere in it return junk and writes are dropped, with no
  fault or stall (measured, claude-log.md). Data another task or an interrupt
  uses needs that task held off during captures first.
- Lap timer seats: heap (~8 KB for 8).
- UART interrupt handler, ring buffer and the FreeRTOS setup code only its
  driver uses: flash (`hot_iram.lf`, `widscan58_ringbuf_cold`).
  `CONFIG_UART_ISR_IN_IRAM` would take ~2.3 KB.
- RMT (WS2812) driver IRAM options: off in `sdkconfig.defaults`.
- Task suspend/resume in the scanner would add ~550 B; not used.

## Boot and host protocols

The firmware has two host protocols (`firmware/src/proto/commands.c`):

- **Lap timer mode** (`PROTOCOL RH`, the boot default): RotorHazard's node
  protocol (`src/proto/rh.c`). The board boots silent and sends nothing until
  asked, as a RotorHazard server expects of a node; there is no `READY` line.
  Input bytes `A`–`P`, `S` and `T` (unused by RotorHazard) start one of our
  text command lines; only the commands in `rh_allowed` work there.
  Details: [claude-laptimer.md](claude-laptimer.md).
- **Monitor mode** (`PROTOCOL MONITOR`): our text commands and binary frames.
  The web UI, `widscan58cli.py` and `tools/flash.sh` switch to it themselves;
  with `pio device monitor` or a terminal, type it. A lone RotorHazard probe
  byte (0x22) after 100 ms of input silence switches back to lap timer mode,
  so a RotorHazard server can take over a port a monitor left streaming.

Each mode keeps its own scan settings across switches. Every
`PROTOCOL MONITOR` applies `METRICS FULL`; every switch to lap timer mode
(command, probe takeover, boot) applies the saved lap timer defaults.

The device→UI frame layout has no compatibility guarantee: change it in the
firmware and the web UI together.

If a boot step fails, the firmware prints
`ERR boot <step> <error> heap=… largest=…` every second (once a host has
sent something) instead of reboot-looping.

`radio/c5/chip_c5.c` clears `PCR_CPU_WAIT_MODE_FORCE_ON` so the CPU clock stops in WFI
(IDF leaves it set on the C5).

## Idle (C5)

1 s after the scan stops (`IDLE_AFTER_US`, `scanner.c`), or at once after
`SCAN STOP`, the scanner task calls `radio_sleep` (`radio_c5.c`):

- `esp_wifi_stop`: the PHY and its tracking timer off.
- The CPU moves from 240 MHz on the PLL to the crystal (48 MHz).

USB, the UART, commands and the status LED keep working. Any scan or `RAWIQ`
wakes it (`radio_wake`, ~4 ms: CPU back, Wi-Fi started as in
`boot.c`, calibration cache cleared, so the first rotation recalibrates).
`STATUS?` reports `idle` and `wake_us` (the last wake-up).

- Gain, filter and calibration settings may change while idle: the radio
  keeps them for the first tune. `gain_max` is the value from before the
  sleep (the modem's registers are out of reach).
- USB current at 5.23 V: 91 mA at boot idle before, 13.7–14.4 mA now
  (monitor mode, scan stopped; 15.1 mA with telemetry streaming).
- The PLL stays on: the USB PHY runs from it. When the CPU leaves the PLL,
  IDF gates the PLL output it ran from, and a USB (RTS) reset keeps that gate;
  the bootloader then switched to it and hung with USB dead (a RotorHazard
  port open on an idle board, 2026-11-14). `radio_sleep` keeps it ungated (no
  measurable cost).
- Below 48 MHz saves little (12 MHz: −2.3 mA). Light sleep would drop USB
  (no USB Serial/JTAG in light sleep on the C5).

claude-log.md, "Idle power on the C5". The S3 has no idle mode (`radio_sleep` is a
no-op).

## Host UART (C5)

UART0 on its own pins, TX GPIO11 and RX GPIO12 by default (D6/D7 on the XIAO;
not strapping pins), at 921600 baud 8N1. It mirrors the USB port's protocol in
both modes, so a host such as a Raspberry Pi reaches the ROM's download mode
and our firmware on the same wires (the ROM's boot banner goes out on TX at
115200 first). User wiring and Raspberry Pi setup: [uart-notes.md](uart-notes.md).

- **Never `uart_driver_delete` it:** that gates UART0's clock, which triggers
  the C5 rev 1.0 USB-reset bug ([claude-flashing.md](claude-flashing.md)).
- **One port is active at a time** (`link_serial.c`, the transport under
  `link.c`'s queue and framing): input on the other one makes it active, drops
  the output queued for the old one, and the command task drops its partial
  line and RotorHazard write. `STATUS?` `link`: `usb` or `uart`; `local` on a
  display board running the scanner ([../display/CLAUDE.md](../display/CLAUDE.md)).
- **Buffers:** the 16 KB output queue is the only output buffer for both. The
  USB driver keeps a 2 KB TX ring (feeding the endpoint) and 512 B RX; the
  UART driver 512 B RX and no TX ring (`uart_write_bytes` goes straight to
  the FIFO from the link task), ~1.4 KB of heap. ~330 B of static RAM below the
  RF dump bank.
- **Pins** go through the GPIO matrix in `gpio_out.c`, not `uart_set_pin`,
  which reserves the TX pin (it would read as `x` in `GPIO?`). RX with no pin
  reads a constant idle line.
- **Reads:** `port_read` returns what the UART has as soon as anything
  arrives, as USB does. Asking the driver for a full buffer waited out the
  20 ms read timeout on every RotorHazard request (2026-11-11; the fix not yet
  run on hardware). Before it, tested with the display as the UART host
  ([../display/CLAUDE.md](../display/CLAUDE.md)): monitor mode's ~37 KB/s of
  frames, and lap timer polling at 180 ms for 8 seats.
- `widscan58cli.py` and `serial_bridge.py` open ports at 921600 (USB ignores
  the rate).
- `BOOTLOADER` works over the host UART (the display's passthrough flashing
  uses it), unlike over USB.

## GPIO settings (`src/gpio_out.c`)

`GPIO <n> NONE|LOW|HIGH|TX|RX|LED|WS2812` sets outputs applied at boot, e.g.
an antenna switch (Waveshare ESP32-C5-Zero: GPIO26), the host UART's pins and
the status LEDs. Command syntax in [claude-cli.md](claude-cli.md).

NVS layout written by `GPIO SAVE` (applied right after the link starts,
`widscan58_boot` in `boot.c`):

- Outputs in base 3 per GPIO number, 40 per `u64` key: `gpio0`, `gpio1`.
- The UART pins as `u16` key `uart`, erased while they are the defaults.
- The LED pins as `u16` key `leds`, erased while there are none.

`GPIO RESET` erases every key.

## Status LEDs (`src/status_led.c`)

`GPIO <n> LED` (one LED, lit when the pin is low) and `GPIO <n> WS2812` (one
WS2812), one pin each.

- **Behaviour:** on while scanning, blinking at 1 Hz otherwise. The WS2812
  (`scan/led_color.h`, host-tested) does the same in green, and in lap timer
  mode is red while any seat is in a crossing (EnterAt reached, not yet below
  ExitAt), fading back to green over 500 ms. `lap.c` latches each crossing's
  start (`entered`) and the tick takes it (`rh_take_crossing`), so a crossing
  shorter than the tick still shows.
- **"Scanning"** means the scan loop is hopping (`scanner_scanning`): not
  before `scanner_start`, not after `SCAN STOP`, and in lap timer mode not
  until a server or the web UI sets a seat's frequency, nor after it stops
  polling (`HOST_TIMEOUT_US`). A board with no host blinks.
- **Implementation:** a 25 ms `esp_timer`, only while a pin is assigned;
  nothing is allocated before that (~840 B of heap with a WS2812). The WS2812
  goes out through the RMT, one frame per colour change, brightness
  `LED_LEVEL` (40 of 255), bytes in WS2812's GRB order (a board wired as RGB
  shows red and green swapped). The RMT driver reserves the pin;
  `status_led.c` revokes that, or `GPIO?` would show it as not available.
- **Cost:** below the run-to-run spread on a seat's update interval (lap timer
  mode, 8 seats, 2026-11-06, 6 runs of 400 `loop_time` samples each, sd of the
  runs' means 7–14 µs): mean 2037.8 µs with no LED, 2035.2 with a WS2812 idle,
  2031.6 with noise crossings fading it (~4 passes/s); medians 1978.0, 1978.2,
  1979.0. A 20 ms tick measured the same. A handful of samples per run is too
  few: the tick lands in about 1 rotation of 13, and 24 samples per run showed
  a false +1.5 %.
