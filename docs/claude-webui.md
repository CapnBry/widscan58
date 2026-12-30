# Web UI

Developer notes for `web/`: a Vite + TypeScript dashboard over Web Serial,
with a simulator, a bridge client and record/replay. Overview in
[../CLAUDE.md](../CLAUDE.md); tests in [claude-testing.md](claude-testing.md).

```sh
cd web
npm install
npm run dev        # http://localhost:5173
```

Published to GitHub Pages by CI (`.github/workflows/pages.yml`): the release,
the newest tag on main, at https://capnbry.github.io/widscan58/, and the head
of the `dev` branch at https://capnbry.github.io/widscan58/dev/. A Pages
deployment replaces the whole site, so every deploy carries both; each build
is kept 90 days as an artifact named after its commit and the workflow's hash,
and a run builds only the half without one (a push to dev builds dev, a push
to main with a new tag the release; a push to main without one deploys
nothing). Tags start no run: push a release tag with main (`git push
--atomic origin main <tag>`), or run the workflow by hand after pushing it
alone. Running the workflow by hand deploys anyway, with "rebuild" building
both. Pull requests only build.

The dev build is `WIDSCAN58_CHANNEL=dev npm run build` (`vite.config.ts`): the
cache prefix `widscan58dev-` instead of `widscan58-`, the manifest's name
"Widscan58-dev" and `id` `/widscan58/dev/` (a separate app), and "-dev" in
the title and header. Without the variable the build is the release one.
localStorage is still shared between the two (same origin).

## Design

Vite + TypeScript, vanilla DOM, Canvas2D; builds to a static bundle.

- **Profile-driven:** on connect the UI sends `INFO` and `PROFILE?`. Channel
  names, frequencies, windows, panorama span and axis labels all come from the
  profile, so the same UI shows R1–R8 at 2.4 GHz on the S3 and at 5.8 GHz on
  the C5. The S3's frequencies are shown as tuned (2.4 GHz). The channel plan,
  hop mode and gain are kept in localStorage and sent on every connect.
- **Transport:** the stream parser (`proto/`) splits text lines from binary
  frames, checks the CRC, resynchronises on the magic and counts resyncs. One
  command is outstanding at a time while streaming. Frame layouts mirror
  `firmware/src/include/frames.h` ([claude-firmware.md](claude-firmware.md),
  "Frames").
- **Simulator** (`web/src/mock/`): generates the same frames for either
  profile, so the UI runs without hardware; recordings replay through the same
  parser.

## Connecting

- **Connect device:** Web Serial; Chrome, Edge, Firefox and Android Chrome all
  work, flashing included. Chrome remembers the grant, so later visits and
  board resets reconnect automatically. Connect and Flash use the granted
  board when there is exactly one (`grantedEspressifPorts`) and show the
  chooser only for none, several, or a granted board that does not open. On
  Android (WebUSB) Android's own "Allow access" prompt still appears once per
  plug-in or app start; a page can't remember that one.
- A connected tab reconnects by itself when the board comes back (after a
  flash or reset): click Disconnect before using other tools on the port.
- "The device has been lost" right after connecting: the tty was left at
  VMIN=0 ([claude-flashing.md](claude-flashing.md)).
- **Simulate**, or `http://localhost:5173/?sim`: synthetic VTXs, Wi-Fi bursts,
  board spurs and IMD3 products. It simulates the C5 (`c5-race`: 80 MS/s,
  whole-MHz LOs, the C5's measured spurs); `?sim=s3` simulates the S3's scaled
  band (`s3-race24`), for the Simulate button too. It boots in lap timer mode
  like the firmware and flies a pass past every seat every 5–9 s. It scans
  the 2.4 GHz band too (Wi-Fi bursts on channels 1/6/11, no VTXs).
- **Bridge:** `python3 tools/serial_bridge.py`, then
  `http://localhost:5173/?bridge=ws://127.0.0.1:5809`. Not from the HTTPS
  Pages site (Chrome blocks it from reaching a localhost WebSocket); use the
  local dev server.
- **Record / Replay:** saves the raw stream to a `.widscan58` file and plays
  it back. The frame layout is not kept compatible across firmware versions,
  so recordings only replay with a UI built from the same version.

## Menu (☰, top left)

Monitor mode / Lap timer mode / Power meter mode, GPIO Configure, and the
dark-mode switch. The mode choice is remembered and applied on every connect
(`PROTOCOL?`, then `PROTOCOL MONITOR|RH`; firmware without `PROTOCOL` is
monitor only; power meter mode runs the monitor protocol).

**GPIO Configure** (`views/gpioDialog.ts`, `model/gpio.ts`): each GPIO's
setting (not its live level) as Unused / Low / High / TX / RX / LED / WS2812,
on tabs of 8 pins in one column (a tab with unsaved pins is in `--warning`),
the single-pin roles outlined (TX `--s2`, RX `--s3`, LED `--s4`, WS2812
`--s5`). A click sends `GPIO <n> …` (in effect at once) and reads `GPIO?`
back. Pins whose setting differs from the saved one have the name and the
saved option's text in `--warning`, with a note that they need Save
(`GPIO SAVE`) to survive a restart. Revert puts the saved ones back; Defaults
(`GPIO RESET`, no confirmation) the built-in ones.

**About** (below them): links to the GitHub project and shows the connected
device's firmware version (from `INFO`; over Web Serial also a newer version
the page can flash).

## Monitor mode

Panorama, waterfall, channel zoom and RSSI history, and the channel plan.

- **Channels → Edit** sends `CHANNELS …` on every connect. Seats in lap timer
  mode take the same plan's channels in frequency order.
- The panorama spans the LO segments scanned (`bandRange`,
  `views/panorama.ts`; `band_khz`, 5645–5945 MHz, only before the first
  spectrum), so board spurs and channels outside the scanned channels' span
  are not shown.
- **2.4 GHz band** (`ISM_CHANNEL` "2G4", `model/channelPlan.ts`): the channel
  dialog's "2.4 GHz band" button replaces the selection, and any 5.8 GHz
  channel replaces it. The panorama and waterfall show the band without
  channel marks; Channel zoom, RSSI history and the lap timer's Levels graph
  show a "Disabled in 2.4 GHz mode" notice (`drawNotice`, `util/canvas.ts`);
  the lap timer seats are all off (`channelMhz` has no 2G4), and Edit channels
  stays available to switch back. Monitor views test the device's profile
  (`isIsmProfile`), the lap timer page the stored plan (`isIsmPlan`).

## Lap timer mode page

`web/src/model/timer.ts`, `views/timer.ts`; seats card "Timer seats".

- **Polling:** as RotorHazard's server does, every 100 ms: per seat, select it
  and read the pass stats and one queued peak/nadir.
- **Seats:** each seat's level with EnterAt/ExitAt (editable; "now" = average
  of the last second; kept in localStorage and written on connect; a metric
  change leaves them as they are), a level graph with passes, the detection
  events with lap times.
- **Receiver settings:** the page takes the metric and receiver settings from
  the device (`CONFIG?`) and never sets them on connect. Receiver (gain, LO
  plan, FFT size, output value) → Save sends `CONFIG SAVE`, Reset
  `CONFIG RESET`.
- **Laps** (`web/src/model/laps.ts`): a pass under the minimum lap (5 s)
  after the last counted one is listed as ignored; each seat keeps its fastest
  3 consecutive laps (tile, and an event row for each new record). Clear, a
  seat's channel change, a device restart and a reconnect break a run (no lap
  across them); only Clear drops the fastest.
- **Events options** (gear by Clear, `views/timerEventsDialog.ts`):
  - Display (saved in `UiSettings`): list enter/exit events, list new fastest
    runs (the tiles show them either way), Keep screen on (a screen wake lock
    while any device is connected, `util/wakeLock.ts`; greyed out without
    `navigator.wakeLock`).
  - Lap processing (`TimerModel.lapRules`, saved with the thresholds; a change
    recomputes from the passes since Clear): minimum lap on/off and 0–999 s,
    fastest consecutive laps on/off and 2–99 laps (off: no tile row, no
    records).
  - Voice callouts (`util/speech.ts`, the browser's speech synthesis, a Google
    voice when there is one; saved in `UiSettings`): each lap as channel and
    seconds to 0.1 ("R4 13.7"), with volume, rate, pitch and a Test button;
    hidden while off; greyed out with an error line when the browser has no
    speech synthesis or no voices (Firefox on Linux without a speech service
    has the API but no voices, and speaks nothing).
- Disconnect before a RotorHazard server opens the port.

## Power meter mode

`web/src/model/power.ts`, `views/power.ts`: the power at a VTX's connector,
through an attenuator, in dBm and mW per channel.

- Only as accurate as the attenuation entered (attenuators often differ from
  their rating), so the warning dialog presents it as a relative reading for
  the user's setup. The page opens with the attenuator warning and size table
  (`ATTENUATOR_TABLE`). Below the channel cards a yellow note says the values
  are approximate, from a calibration with a single C5 (keep it short,
  without numbers).
- It sets the scan the calibration was made with (`MODE SINGLE`,
  `GAIN MANUAL 0`, `WIN 15000000 15000000`, `SPEC 0 …`) and puts monitor
  mode's windows and spectrum back on leaving (the channel plan, LO mode and
  gain come back with the stored device settings).
- Per channel: the mean power over the smoothing time (Off, 0.1–3 s, all
  channels; `UiSettings`), less the window's noise, both leaving out the
  captures that clipped (OVER when more than half of the window clipped; with
  smoothing Off, when the latest capture clipped), plus the calibration offset
  (`CALIBRATION`) and the attenuation entered. "Over range" above −5 dBm at
  the input, "uncalibrated" outside the calibrated frequencies. Calibration
  status in [claude-rf.md](claude-rf.md).

## Flash device

`web/src/serial/flasher.ts` flashes the firmware the page was deployed with
(binaries from `web/public/firmware`, staged by CI with
`tools/pages_firmware.py`, never committed).

- **Config preset** dropdown (`model/flashPresets.ts`, one list grouped by
  `group`; keep the "Hardware" and "Displays" groups sorted by name in the
  source), always
  starting at None: `eraseFlash` runs esptool's erase_flash before writing,
  and `commands` go to the board after it.
- **Displays** presets (`display`, a board in `display/boards/`) write the
  displays' firmware from the manifest's `displays` instead of the scanner's:
  both are ESP32-C5s, so only the user can tell them apart. Every board has
  the same firmware files plus its own `board.bin`, the pins and drivers, in
  the same write. Nothing is erased (the NVS, so the display's settings and
  touch calibration, stays), no commands are sent (its USB port is only the
  display's console), and the page does not auto-reconnect to it until it is
  reloaded. To add a board: `display/boards/<name>.json` and the preset (a
  unit test checks that every board has one).
- A preset's commands must save what they set (`GPIO SAVE`, `CONFIG SAVE`).
  They run in lap timer mode, the mode the board boots in, so only
  `rh_allowed` commands work.
- After the watchdog reset the USB device re-enumerates, often as another
  port: `applyPreset` tries the flashed port and any Espressif port granted
  since before flashing (`flashedBoardPorts`; never another board that was
  already granted), sends `INFO` until the firmware answers (up to 30 s),
  sends the commands, stops at the first `ERR` and closes the port; only then
  `finished` lets auto-reconnect take the port. With no commands nothing is
  sent.

## Installable / offline (PWA)

`public/manifest.webmanifest`, icons from `public/icon.svg` and
`icon-maskable.svg` (PNGs made with `rsvg-convert`, committed), `sw.js` and
`src/util/pwa.ts`.

- The manifest's `id` is `/widscan58/`. It resolves against the origin, not
  the manifest, and other apps share the origin: `./` would be the whole
  site.

- The build (`vite.config.ts`, `pwaPlugin`) writes `dist/sw.js` with the
  page's files (`FILES`: public files and the entry's static imports), the
  rest (`FLASH_FILES`: the firmware and the flasher's code, esptool-js and its
  chip stubs) and a cache name from a hash of all of them, so a firmware-only
  deploy updates the app too.
- `FLASH_FILES` (~3 MB, two thirds of it the display's) are fetched when
  flashing, only the build being flashed, and kept for offline use until the
  next deploy; the worker's status lists the builds that are complete. In the installed app (`isInstalledApp()`:
  display-mode standalone etc.), the flash dialog has "Make firmware available
  offline": it downloads them now and with every update (cache `…-fw`; the
  setting is the `widscan58-prefs` cache, `widscan58dev-prefs` on the dev site, which the worker can read). Offline
  without the firmware, the dialog says so and disables Flash; a download that
  fails while flashing (`OfflineError`) says so too.
- Page loads are network first: `index.html` is fetched with
  `cache: "no-cache"` (Pages sends max-age=600) and a 3 s timeout
  (`NAV_TIMEOUT_MS`), the cached one only when that fails, so a deploy shows
  on the first load after it.
- Cache storage is the origin's (capnbry.github.io), shared with other apps
  there: the worker deletes only its own prefix's caches (`PREFIX`,
  `widscan58-` or the dev site's `widscan58dev-`), and an online page load
  that finds `index.html` missing from `CACHE` refills `FILES` (`refill()`), so
  another app wiping our cache (fnb48-web did) costs one online launch, not
  offline use until the next deploy.
- The new worker installs silently in the background. There is no install or
  update prompt; keep it that way.
- Only `npm run build` output registers it (not the dev server): test with
  `npx vite preview`.
