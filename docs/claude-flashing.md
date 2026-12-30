# Flashing and recovery

Developer notes for getting firmware onto the boards and getting them back
when something goes wrong. Overview in [../CLAUDE.md](../CLAUDE.md).

## ESP32-C5 (XIAO, chip rev v1.0)

Uploads work hands-free:

```sh
RX_ENV=esp32c5 tools/flash.sh      # or: cd firmware && pio run -e esp32c5 -t upload
```

The C5 bootloader goes at **0x2000**, not 0x0.

**ROM bug** ([esp-idf#18089](https://github.com/espressif/esp-idf/issues/18089)):
after a USB (RTS) reset, rev v1.0 silicon hangs with USB dead if UART0's clock
was gated. The firmware re-enables that clock at boot (and never deletes the
UART0 driver, [claude-firmware.md](claude-firmware.md)), so this only bites
before our firmware is running, e.g. on a board flashed with something else.
Recover with BOOT + RESET, then `RX_ENV=esp32c5 tools/flash.sh --manual`.

The same symptom (USB dead after an RTS reset) also came from a gated PLL
output after idle; see "Idle" in [claude-firmware.md](claude-firmware.md).

## ESP32-S3

**Flashing is not fully reliable** (claude-log.md, "Open: flashing reliability").
Uploads sometimes fail partway through, and a failure after the erase step
leaves the board unbootable (the ROM prints `invalid header: 0xffffffff`).
Don't sink time into it. The reliable path:

1. Hold BOOT, tap EN, release BOOT.
2. Run `tools/flash.sh --manual`, or from `firmware/.pio/build/esp32s3`:
   `esptool --before no-reset --after watchdog-reset write-flash 0x0 bootloader.bin 0x8000 partitions.bin 0xf000 ota_data_initial.bin 0x20000 firmware.bin`

`pio run -e esp32s3 -t upload` (esptool's `usb-reset`) usually works with no
buttons.

## Notes for both

- Use `--after watchdog-reset`: an RTS reset does not always leave download
  mode (on the C5 it never does).
- Ways into the bootloader: esptool's `usb-reset` (automatic on upload), or
  hold BOOT while pressing EN. The `BOOTLOADER` command left the board
  unresponsive in testing over USB; over the C5's host UART it works (the
  display's passthrough flashing uses it, [../display/CLAUDE.md](../display/CLAUDE.md);
  2026-11-11).
- `tools/flash.sh` is experimental. It switches the board to monitor mode
  after flashing and leaves the tty at VMIN=1.
- Restore the S3's original WebSDR firmware:
  `esptool --chip esp32s3 -p /dev/ttyACM0 write-flash 0 backup/websdr-s3-flash-4MB.bin`
  (`backup/` is local only).

## "The device has been lost" in the web UI

Right after connecting, while the board stays plugged in: an earlier pyserial
user of the port (esptool, `pio device monitor`, a script) left the tty at
VMIN=0, and Chrome (up to at least 153) reads that as a lost device. Fix:
`stty -F /dev/ttyACM0 min 1`, or press RESET. `tools/flash.sh`,
`widscan58cli.py` and `serial_bridge.py` leave the port in the right state
(`tools/ttyfix.py`); `pio run -t upload` does not, so run the `stty` after it
before handing the port to the web UI.

Only one program can hold `/dev/ttyACM0` at a time (browser tab, bridge,
`widscan58cli.py`, esptool). A connected web UI tab reconnects by itself when
the board comes back after a flash or reset: click Disconnect before using
other tools.

## In-page flasher

The web UI flashes the firmware it was deployed with; see "Flash device" in
[claude-webui.md](claude-webui.md). CI stages the binaries with
`tools/pages_firmware.py`; the scanner for `esp32c5` (`FW_ENVS` in
`.github/workflows/`) and the ESP32-C5 displays' one image, `c5display` (`DISPLAY_ENVS`), are
published. Each display board's `board.bin` goes with it
([../display/CLAUDE.md](../display/CLAUDE.md), "C5 board configuration").
