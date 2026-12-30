// "Config preset" in the flash dialog: which firmware to write, commands sent to the board once it runs
// the new firmware, and whether to erase its flash first. The board boots in
// lap timer mode, where all of these work (firmware commands.c, rh_allowed).
// GPL-3.0-or-later.

export interface FlashPreset {
  name: string;
  /** Dropdown section; a preset's section is the group of the ones around it. */
  group: string;
  /** Erase the whole flash before writing the firmware (esptool's erase_flash). */
  eraseFlash?: boolean;
  /** A display board: its name in display/boards/. The displays' firmware
   *  with this board's configuration is written instead of the scanner's
   *  (tools/pages_firmware.py). It has no text commands on USB. */
  display?: string;
  /** Each must answer OK; empty: nothing is sent after flashing. */
  commands: string[];
}

const CLEAR = ["CONFIG RESET", "GPIO RESET"];

/** In display order: keep each group together, and "Hardware" and "Displays" sorted by name. */
export const FLASH_PRESETS: FlashPreset[] = [
  { name: "None", group: "Basic", commands: [] },
  { name: "Erase flash", group: "Basic", eraseFlash: true, commands: [] },
  { name: "Espressif C5 DevKit", group: "Hardware", commands: [...CLEAR, "GPIO 27 WS2812", "GPIO SAVE"] },
  { name: "Seeed Studio XIAO C5", group: "Hardware", commands: [...CLEAR, "GPIO 27 LED", "GPIO SAVE"] },
  {
    name: "Waveshare C5 Mini - Builtin Antenna",
    group: "Hardware",
    commands: [...CLEAR, "GPIO 26 LOW", "GPIO 27 WS2812", "GPIO SAVE", "GAIN MANUAL 40", "CONFIG SAVE"],
  },
  {
    name: "Waveshare C5 Mini - External Antenna",
    group: "Hardware",
    commands: [...CLEAR, "GPIO 26 HIGH", "GPIO 27 WS2812", "GPIO SAVE"],
  },
  { name: "NiceMCU C5 2.8IPS (untested)", group: "Displays", display: "nicemcu", commands: [] },
  { name: "RockBase NM-CYD-C5", group: "Displays", display: "nmcyd", commands: [] },
];

/** What the selected preset does to the board's settings; null for None. */
export function presetWarning(p: FlashPreset): string | null {
  if (p.display)
    return (
      `Only for the ${p.name}: installs the display firmware, with the scanner built in. ` +
      "The device's configuration is kept. The touchscreen controls it; this page cannot connect to it."
    );
  if (p.eraseFlash) return "The whole flash is erased before flashing: the device loses its configuration.";
  if (p.commands.length) return "The device's configuration is erased after flashing and replaced by this preset.";
  return null;
}
