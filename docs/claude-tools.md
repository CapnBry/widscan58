# Host tools (`tools/`)

Python and shell tools that run on the development machine. Overview in
[../CLAUDE.md](../CLAUDE.md); the device's own commands in
[claude-cli.md](claude-cli.md).

Serial tools open ports at 921600 baud (USB ignores the rate, the C5's host
UART needs it) and leave the tty at VMIN=1 (`tools/ttyfix.py`), so the web UI
can open the port afterwards. Only one program can hold the port at a time.

## Talking to the board

- **`widscan58cli.py`**: `info`, `monitor`, `rawiq`, `spectrum`, `cmd`,
  `bootloader`. Switches the board to monitor mode itself. User guide:
  [cli-python.md](cli-python.md).
- **`serial_bridge.py`**: serial ↔ WebSocket bridge (ws://127.0.0.1:5809) for
  headless tests and remote viewing; the web UI connects with
  `?bridge=ws://127.0.0.1:5809`.
- **`ttyfix.py`**: leaves a serial port at VMIN=1 after pyserial use.

## Building and flashing

- **`flash.sh`**: build and flash with esptool (experimental). `--manual`
  after BOOT + EN; `RX_ENV=esp32c5` for the C5. See
  [claude-flashing.md](claude-flashing.md).
- **`pages_firmware.py`**: stages the built firmware (the scanner's and the
  displays', by board) into
  `web/public/firmware` for the in-page flasher (used by CI).
- **`check_phy_abi.sh`**: compares the private PHY functions we call between
  two ESP-IDF versions ([claude-firmware.md](claude-firmware.md)).
- **`gen_twiddle.py`**: generates `firmware/src/dsp/fft_twiddle_q15.h` for
  the radix-4 FFT.

## Lap timing

- **`rh_check.py`**: runs RotorHazard's own node interface code (from
  `ref/RotorHazard`) against the board: discovery, seats, polling, passes,
  comm errors. Options and rules in [claude-laptimer.md](claude-laptimer.md).
- **`lapcapture/`**: flight captures for lap detection. Records one channel's
  raw levels (on this machine's USB port, or on the RotorHazard host over
  ssh), replays them through `lap.c` at two plateau tolerances and plots each
  pass, optionally against reference (camera) pass times. Usage in its
  `NOTES.md`.

## RF power

- **`powercal.py`**: power calibration (dBFS → dBm). Sweeps a VTX (Betaflight
  MSP) over channels and power levels on an ImmersionRC RF Power Meter v2 and
  on the C5 at each gain, then fits the offset per gain and channel
  ([claude-rf.md](claude-rf.md)).
- **`vtxpower.py`**: VTX output table and graph. Sweeps Raceband × the VTX
  table's power levels (Betaflight MSP) on an ImmersionRC RF Power Meter v2,
  never above `--max-mw` (default 500) at the meter, through `--attn`, by
  label or by reading; reports the VTX's own output.
  - `--quick`: a fast, noisier run.
  - `--title`, `--output-w`: the output.
  - `--widscan58`: measure on a C5 as the web UI's power meter mode does
    instead (`--attn` required, limit −5 dBm at its input).
  - Usage and safety rules in its docstring. `tools/vtxpower_test.py` tests it
    against a simulated FC and meter over ptys, no hardware needed.
