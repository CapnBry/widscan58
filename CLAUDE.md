# Widscan58: developer notes

FPV channel scanner that uses the ESP32's built-in radio as an SDR, through the
raw I/Q debug path found by [ESPARGOS/esp-sdr](https://github.com/ESPARGOS/esp-sdr).
The user-facing description is in [README.md](README.md). Developer notes are
in `docs/claude-*.md` (index below); the dated measurements and decisions
behind them are in [docs/claude-log.md](docs/claude-log.md).

License: GPL-3.0-or-later. Files derived from esp-sdr say so in their headers;
keep that for anything new that is copied or derived from it.

## Hardware

- **ESP32-C5** (Seeed XIAO ESP32-C5, chip rev v1.0): the real target, 5.8 GHz.
  ~4.0 ms/hop, ~60 rotations/s over R1–R8 at the default settings. Also scans
  the 2.4 GHz band (spectra only). Native USB port plus a host UART on UART0
  (TX GPIO11, RX GPIO12, 921600 baud) that mirrors it, for a Raspberry Pi or
  the stand-alone display.
- **ESP32-S3**: a scaled 2.4 GHz mock-up of the 5.8 GHz band (docs/claude-rf.md,
  "Band profiles"); development only, not published.
- Optional per-board GPIO: antenna switch outputs, host UART pins, a status LED
  or WS2812, all set with `GPIO` commands and saved in NVS.

## Software architecture

| Path | What |
|---|---|
| `firmware/` | PlatformIO + ESP-IDF 5.5.5 (pioarduino). `src/radio/` is the only target-specific code: tuning, calibration, raw capture, idle. `src/scan/`: scan planner (channels → LOs), scanner task, metrics, lap detection (`lap.c`), band profiles. `src/dsp/`: Welch PSD on one FFT, S16R (rounded 16-bit). `src/proto/`: text commands and frames (`commands.c`), RotorHazard node protocol (`rh.c`), the output queue and framing (`link.c`) over the USB/UART transport (`link_serial.c`). `src/widscan58.cmake` is the scanner's build recipe (sources, requirements, linker fragments and wraps), shared with `display/`; `src/include/` holds its public headers (`widscan58.h`: boot, start, the link's transport; `frames.h`: the wire protocol). |
| `web/` | Vite + TypeScript dashboard over Web Serial: monitor, lap timer and power meter pages, simulator, bridge client, record/replay, in-page flasher, PWA. |
| `display/` | Stand-alone display on the C5's host UART (ESP32-2432S028R "Cheap Yellow Display"; an LCDwiki 3.5" ESP32-S3 board in progress). Own notes: [display/CLAUDE.md](display/CLAUDE.md). |
| `tools/` | Python/shell host tools: CLI client, serial↔WebSocket bridge, flashing, RotorHazard check, lap captures, power calibration, VTX power sweeps. |
| `.github/workflows/` | Builds firmware + web UI, publishes to GitHub Pages: the newest tag on main at https://capnbry.github.io/widscan58/, the `dev` branch at https://capnbry.github.io/widscan58/dev/ (docs/claude-webui.md). Published firmware: the scanner for `esp32c5` (`FW_ENVS`) and the ESP32-C5 displays (`c5display`, one image for all of them; `DISPLAY_ENVS`). |
| `images/` | README screenshots. |
| `ref/esp-sdr/`, `ref/RotorHazard/` | Reference checkouts, not tracked: `git clone https://github.com/ESPARGOS/esp-sdr ref/esp-sdr`, `git clone https://github.com/RotorHazard/RotorHazard ref/RotorHazard`. RotorHazard's license (MIT with no-AI-training terms) differs from ours: interoperate with it, don't copy its code. |
| `backup/` | Full flash dump of the S3 as it arrived (esp-sdr WebSDR firmware). Local only. |

**Scan loop:** the scanner steps through up to eight FPV channels, grouping
channels within 40 MHz under one LO. Each hop tunes, captures (4096 samples at
80 MS/s on the C5 by default), runs a 4-segment Welch FFT and computes per
channel RSSI, noise floor, SNR, peak and video center, plus a decimated
display spectrum. The next LO is tuned right after each capture so its settle
overlaps the DSP. Rotations are capped at 1050 /s. The C5 idles (radio off,
CPU on the crystal) 1 s after scanning stops.

**Key constraints (C5):**

- The scan loop runs from IRAM; mark new hot-path functions `IRAM_ATTR` (or
  place them in `hot_iram.lf`).
- Static RAM below the RF dump bank is down to ~2.5 KB: put new
  state on the heap. A link error "RF dump bank overlaps BSS" means it ran out.
- The firmware calls private PHY functions: run `tools/check_phy_abi.sh`
  before changing the platform/IDF version.
- Never delete the UART0 driver (rev v1.0 ROM USB-reset bug).
- The device→UI frame layout has no compatibility guarantee: change the
  firmware and web UI together.

## Modes

The firmware has two host protocols; the web UI adds a third page on top of
monitor mode.

- **Lap timer mode** (`PROTOCOL RH`, the boot default): the board boots silent
  and answers RotorHazard's serial node protocol as one node with 8 seats; a
  RotorHazard server uses it unchanged. Crossings are detected on the board
  (running median, EnterAt/ExitAt, pass at the middle of the peak plateau).
  The scan stops after 5 s without RotorHazard polls. Only a subset of our
  text commands works here. Call it "lap timer mode"; use RotorHazard's name
  only for their protocol, server and code.
- **Monitor mode** (`PROTOCOL MONITOR`): our text commands and binary frames,
  used by the web UI and `widscan58cli.py` (both switch to it themselves). A
  RotorHazard probe byte after 100 ms of silence switches back.
- **Power meter mode** (web UI only, monitor protocol): VTX power in dBm/mW
  through an attenuator, from a single-C5 calibration of R1–R8.

## Common tasks

```sh
cd firmware && pio run -e esp32c5 -t upload   # build + flash the C5 (or: RX_ENV=esp32c5 tools/flash.sh)
cd firmware && pio test -e native             # firmware host tests
cd web && npm install && npm run dev          # web UI at http://localhost:5173 (?sim for the simulator)
cd web && npm test                            # web unit tests
python3 tools/widscan58cli.py cmd 'STATUS?'   # talk to the board
```

- Only one program can hold `/dev/ttyACM0` at a time; a connected web UI tab
  reconnects by itself after a reset, so disconnect it first.
- pyserial tools (esptool, `pio device monitor`, `pio run -t upload`) can
  leave the tty at VMIN=0, and the web UI then reports "The device has been
  lost". Run `stty -F /dev/ttyACM0 min 1` before handing the port back.
- New measurements and investigations go in docs/claude-log.md as a dated
  entry; update the current-state docs to match.
- **Lap timer mode tests:** never `CONFIG SAVE` or `CONFIG RESET` (they change
  the user's saved defaults); set what the test needs after switching, and
  pass settings to `rh_check.py` with `--cmd`, since its port open resets the
  C5.

## Detailed notes

| File | Contents |
|---|---|
| [docs/claude-firmware.md](docs/claude-firmware.md) | Build, slim build, PHY ABI, partition table, design (tasks, LO planner, cal cache, DSP, frames), IRAM and static RAM, firmware version, boot and protocol switching, idle, host UART, GPIO storage, status LEDs |
| [docs/claude-flashing.md](docs/claude-flashing.md) | Flashing both targets, the C5 ROM bug, recovery, bootloader entry, the VMIN/"device lost" problem |
| [docs/claude-rf.md](docs/claude-rf.md) | esp-sdr capture path, band profiles and the S3 scaling, receive path, C5 ADC rate and filters, calibration and tuning, IQ correction, board spurs, 2.4 GHz band, gain and noise levels, power calibration |
| [docs/claude-performance.md](docs/claude-performance.md) | Hop times and update rates per setting, rotation throttle, current draw |
| [docs/claude-cli.md](docs/claude-cli.md) | Every device command, and which ones lap timer mode allows |
| [docs/claude-laptimer.md](docs/claude-laptimer.md) | Lap timer mode: RotorHazard protocol, defaults, level codes, detection, host timeout, `rh_check.py`, testing rules |
| [docs/claude-webui.md](docs/claude-webui.md) | Web UI: design, connecting, simulator, bridge, menu and GPIO dialog, monitor, lap timer and power meter pages, flasher and presets, PWA |
| [docs/claude-tools.md](docs/claude-tools.md) | Host tools in `tools/` |
| [docs/claude-testing.md](docs/claude-testing.md) | Test commands, e2e, README screenshots |
| [docs/claude-log.md](docs/claude-log.md) | Development log (formerly PLAN.md): dated measurements and investigations, the evidence the other files cite; ideas designed but not built |

User-facing docs (not for developer notes): [docs/cli-python.md](docs/cli-python.md),
[docs/RotorHazard.md](docs/RotorHazard.md), [docs/uart-notes.md](docs/uart-notes.md).
