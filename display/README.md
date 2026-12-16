# Widscan58 display

A stand-alone screen for a widscan58: a touch display wired to the ESP32-C5
board's UART pins shows the scanner without a computer or phone, and the
NiceMCU C5 2.8IPS runs the scanner itself, with no second board. It has the
web UI's three modes, monitor (panorama, waterfall and per-channel levels),
lap timer (with spoken lap times through the board's speaker connector) and
power meter, plus a Global screen for the backlight and the widscan58's GPIO
configuration. Swipe left or right to change modes, swipe down for the
mode's settings. The display's own radio also receives RemoteID broadcasts
from drones nearby, independent of the widscan58.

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
| **RemoteID:** drones heard over Wi-Fi or Bluetooth, with signal, height, speed and age | **RemoteID details:** every field the aircraft broadcasts, with reception statistics |

## Hardware

The display is the 2.8" ESP32 "Cheap Yellow Display", **ESP32-2432S028R**
(320x240, resistive touch).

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

### Experimental: 3.5" ESP32-S3 display

A second target, `cyds3`, is for experimenting only: the 3.5" ESP32-S3
display **ES3C35P** (ESP32-S3 with 16 MB flash and 8 MB PSRAM, 480x320 IPS
panel with an ST77922 controller on QSPI, capacitive touch on I2C, USB on
the ESP32-S3's own port). Only the monitor screen is scaled to its larger
screen, as a demonstration; the other screens keep the 320x240 layout in
the top-left corner. There is no sound output, no RemoteID receiver and no
flashing of the widscan58 through it, and it has only been run with the
built-in simulator (`pio run -e cyds3-sim -t upload`). After flashing over
other firmware, unplug it once: its panel only resets at power-up.

### NiceMCU C5 2.8IPS: a complete widscan58

The **NiceMCU-C5E-DEV_2.8IPS V1.0** is an ESP32-C5HR8 (8 MB flash, 8 MB
PSRAM) with a 2.8" 240x320 IPS panel (ST7789 on SPI) and a CST816D
capacitive touch controller. It is a widscan58 in one board: the scanner
firmware (`../firmware/src`) runs in the same image as the display
(`WS_HOSTLINK=local`), on the C5's own 5.8 GHz radio, and the touchscreen is
its main output. There is no link UART and no second C5.

The panel uses the vendor demo's setup (inversion on) turned to landscape
with MADCTL `MY|MV`, so the USB-C ports are on the right. The touch
controller is on I2C at 0x15 (SDA 24, SCL 23, INT 1; no reset line). The
board's RGB LED (GPIO27) and buzzer (GPIO26) are not used yet, and its
BOOT button (GPIO28) toggles the backlight to 1 % and back; the RemoteID
receiver and the lap callouts are not in this build (the radio belongs to
the scanner, and the board has no DAC and amplifier like the CYD's).

The C5's internal RAM below its fixed 128 KB RF capture bank is full, so
the display's zero-initialized state lives in PSRAM (`display_extram.lf`)
and the scanner keeps the internal DRAM. The app partition is 4 MB
(`partitions-8mb.csv`); the flash is 8 MB.

```sh
pio run -e nicemcu -t upload       # the NiceMCU C5 2.8IPS (scanner + screen)
pio run -e nicemcu-sim -t upload   # with the built-in simulator, no radio
```

### RockBase NM-CYD-C5: the CYD with an ESP32-C5

The **NM-CYD-C5** is the standard CYD shape with an ESP32-C5HR8 (16 MB flash,
8 MB PSRAM), a 2.8" 240x320 ST7789 panel (RGB, inversion off) and an XPT2046
resistive touch sharing the panel's SPI bus (SCLK 6, MOSI 7, MISO 2; display
CS 23, DC 24; touch CS 1; backlight 25). Like the NiceMCU it runs the scanner
and the display in one image (`WS_HOSTLINK=local`), so the touchscreen is the
scanner's main output. The product page calls the panel capacitive; the fitted
panel on this board is the resistive XPT2046 in its pinout table.

The panel is landscape with MADCTL `MY|MV` (the vendor's rotation 3), and
the touch panel's raw axes are **inverted** against the display: the default
CYD mapping is close but lands taps a button row off. Run the on-screen
calibration once (four crosshairs 30 px inside the corners); it stores the
affine in NVS under the `touch` namespace and the driver loads it at boot:

```sh
python tools/cydshot.py --port COM3 cmd touchcal
```

Tap each crosshair for about half a second. `touchcal` also works on the CYD
if its fixed mapping ever needs replacing.

```sh
pio run -e nmcyd -t upload       # NM-CYD-C5 (scanner + screen)
pio run -e nmcyd-sim -t upload   # with the built-in simulator, no radio
```

The shared C5 build uses an 8 MB flash layout (`partitions-8mb.csv`, 4 MB
app); the NM-CYD-C5's remaining 8 MB is unused. Its native USB Serial/JTAG is
the console (`COM3` here) and the upload port; `firmware.factory.bin` at
address 0 is the WSL fallback, as on the NiceMCU.

The board's native USB Serial/JTAG is the console and the upload port, so
`tools/cydshot.py --port /dev/ttyACM0` (or `COM17` on Windows) works as
on the ES3C35P. After flashing over other firmware, unplug it once: the
panel's reset is the chip's EN.

If WSL cannot see the native USB port, build with `pio run -e nicemcu`
and flash `.pio/build/nicemcu/firmware.factory.bin` at address 0
with esptool from the host.

## Wiring

The display uses its CN1 connector (GND, GPIO22, GPIO27, 3.3V). Wire TX to
RX each way; the link runs at 921600 baud.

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
connector. As shipped, the board's amplifier is so loud that it pulls down
the input voltage and sounds terrible. Two resistors around the amplifier
(the 8-pin chip by the speaker connector) set its gain, 2 × Rf / Ri:

- Rf, marked `683` (68 kΩ), across the amplifier's pins 4 and 5;
- Ri, marked `472` (4.7 kΩ), on the line from GPIO26.

Replacing the `683` with a `682` (6.8 kΩ) lowers the gain from about 29 to
about 2.9, so full volume is about as loud as 10 % was before. If that is
still too loud, also replace the `472` with a `682`, for a gain of 2.

## Building

```sh
cd display
pio run -e cyd -t upload        # the display, for a widscan58 on its UART
pio run -e cyd-sim -t upload    # with a built-in simulated widscan58, no C5 needed
pio run -e nicemcu -t upload    # NiceMCU C5 2.8IPS (scanner on the same C5)
pio run -e nicemcu-sim -t upload # ... with the simulator
```

The lap callouts are `voice/voice.bin`, made with `tools/gen_voice.py`
(a paid text-to-speech API; see CLAUDE.md). It is in the repository, so a
build does not need to make it.
