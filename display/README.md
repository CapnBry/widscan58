# Widscan58 display

A stand-alone screen for a widscan58, with no computer or phone: either a
touch display wired to the ESP32-C5 board's UART pins, or a display with its
own ESP32-C5 that runs the scanner itself, with no second board. It has the
web UI's three modes, monitor (panorama, waterfall and per-channel levels),
lap timer (with spoken lap times through the board's speaker connector) and
power meter, plus a Global screen for the backlight and the widscan58's GPIO
configuration. Swipe left or right to change modes, swipe down for the
mode's settings. With an external C5, the display's own radio also receives
RemoteID broadcasts from drones nearby, independent of the widscan58.

## Screens

The screenshots below are from the display running its built-in simulator.

| | |
|:---:|:---:|
| ![Monitor mode](../images/display-monitor.png) | ![Lap timer mode](../images/display-laptimer.png) |
| **Monitor:** the band panorama with peak levels per channel, and a waterfall | **Lap timer:** the current lap, the last laps and the fastest three in a row, and the level graph |
| ![Lap timer mode settings](../images/display-laptimer-settings.png) | ![Lap settings](../images/display-lap-settings.png) |
| **Lap timer settings:** receiver gain, a button per seat for its EnterAt/ExitAt levels, the channel plan | **Lap settings:** callout volume, minimum lap and fastest consecutive laps |
| ![Power meter mode](../images/display-powermeter.png) | ![GPIO configuration](../images/display-gpio.png) |
| **Power meter:** each channel's VTX output in dBm and mW, through an attenuator | **GPIO config:** the widscan58's outputs and status LEDs; changed pins show in yellow until saved |
| ![RemoteID receiver](../images/display-remoteid.png) | ![RemoteID details](../images/display-remoteid-details.png) |
| **RemoteID (external C5 only):** drones heard over Wi-Fi or Bluetooth, with signal, height, speed and age | **RemoteID details:** every field the aircraft broadcasts, with reception statistics |

## Hardware

There are two options: a display with an integrated ESP32-C5, or an ESP32
display wired to an external ESP32-C5 board.

### Display with an integrated C5

One board is the complete widscan58: the scanner and the display run on the
same ESP32-C5, with no wiring. Supported board:

- **RockBase NM-CYD-C5**: the 2.8" "Cheap Yellow Display" shape with an
  ESP32-C5 (320x240, resistive touch).

Compared to a display with an external C5:

- The RemoteID receiver is not available: the scanner uses the C5's only
  radio.
- Monitor mode has a lower update rate and a lower resolution: the scanner
  and the screen share one processor.

### Display with an external C5

The display is the 2.8" ESP32 "Cheap Yellow Display", **ESP32-2432S028R**
(320x240, resistive touch), wired to an ESP32-C5 board running the widscan58
firmware (see [Wiring](#wiring)).

This code may not work on every ESP32-2432S028R. Boards sold under that name
come with different LCD controllers, and the panel driver here is modified
for the one on the board it was developed with. That controller identifies
itself like an **ST7789**, but takes the **ILI9341** setup sequence that
TFT_eSPI sends for it (`ILI9341_2_DRIVER`), with these changes from a stock
ILI9341 setup:

- display inversion on (`TFT_INVERSION_ON`), and BGR colour order with
  landscape rotation (MADCTL 0x28);
- after the ILI9341 sequence, the ST7789's own porch, voltage, VCOM and gamma
  values (from TFT_eSPI's `ST7789_Init.h`), since some ILI9341 commands are
  analog settings on an ST7789: without them, blacks show as medium grey;
- the SPI clock raised from 40 to 80 MHz once the panel is set up.

A board with a real ILI9341, or an ST7789 that expects the ST7789 sequence,
can show a mirrored, colour-inverted or shifted picture. The setup is in
`components/display_ui/lcd_ili9341.c` (`panel_init`).

## Wiring

Only for a display with an external C5. The display uses its CN1 connector
(GND, GPIO22, GPIO27, 3.3V). Wire TX to RX each way; the link runs at 921600
baud.

| Display (CN1) | ESP32-C5 board |
|---|---|
| GPIO22 (TX) | GPIO12 (RX) |
| GPIO27 (RX) | GPIO11 (TX) |
| GND | GND |
| 3.3V | 3V3 (optional: powers the C5 board, only while its USB is unplugged) |

GPIO11 and GPIO12 are the widscan58's default UART pins. Leave the C5 board's
USB unplugged when powering it from the display's 3.3V pin: two regulators
would otherwise feed the same rail.

## Sound output

In lap timer mode the display says each lap time through the speaker
connector. The NM-CYD-C5 (integrated C5) sounds pretty good out of the box and
needs no changes.

The rest of this section is for the ESP32 version (ESP32-2432S028R). As
shipped, its amplifier is so loud that it pulls down the input voltage and
sounds terrible. Two resistors around the amplifier (the 8-pin chip by the
speaker connector) set its gain, 2 × Rf / Ri:

- Rf, marked `683` (68 kΩ), across the amplifier's pins 4 and 5;
- Ri, marked `472` (4.7 kΩ), on the line from GPIO26.

Replacing the `683` with a `682` (6.8 kΩ) lowers the gain from about 29 to
about 2.9, so full volume is about as loud as 10 % was before. If that is
still too loud, also replace the `472` with a `682`, for a gain of 2.

## Installing

1. Plug the display into a computer or Android phone over USB.
2. Open the [web UI](https://capnbry.github.io/widscan58/).
3. Click **Flash device** and select the display under **Displays** in the
   **Config preset** list.
4. Follow the steps in the dialog to install the firmware, then unplug the
   display and plug it in again.

Any display not listed in the flash dialog has to be built from source, as
described below. That includes the ESP32-2432S028R; its external ESP32-C5
board gets the regular widscan58 firmware from the same page.

## Building

Building needs [PlatformIO](https://platformio.org/).

```sh
cd display
pio run -e cyd -t upload        # ESP32-2432S028R, for a widscan58 on its UART
pio run -e cyd-sim -t upload    # with a built-in simulated widscan58, no C5 needed
pio run -e nmcyd -t upload      # NM-CYD-C5 (scanner and display on the same C5)
pio run -e nmcyd-sim -t upload  # with the simulator, no radio
```

The lap callouts are `voice/voice.bin`, made with `tools/gen_voice.py`
(a paid text-to-speech API; see CLAUDE.md). It is in the repository, so a
build does not need to make it.
