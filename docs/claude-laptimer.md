# Lap timer mode

The board as a lap timer and RotorHazard timer node. Overview in
[../CLAUDE.md](../CLAUDE.md); user-facing setup in [RotorHazard.md](RotorHazard.md).

## Naming

Called "RotorHazard mode" until 2026-10-25. The name changed as a courtesy to
the RotorHazard developers, so the feature reads as complementary to their
project rather than a copy of it. Describe our functionality as **lap timer
mode**; use RotorHazard's name only for their protocol, server and code
(`PROTOCOL RH`, `rh.c`, `proto/rh.ts`, `RhLink`, `rh_check.py`). The web UI's
lap timer code is `TimerModel`, `views/timer.ts`.

RotorHazard's license (MIT with no-AI-training terms) differs from ours:
interoperate with it, don't copy its code. `ref/RotorHazard` is a reference
checkout for `tools/rh_check.py`.

## Protocol

The board answers RotorHazard's serial node protocol (node API level 36) as
one multi-node processor with 8 seats, like an S32_BPill board with 8
receivers. RotorHazard's server needs no changes: add the port to `GENERAL` →
`SERIAL_PORTS` in its config (e.g. `"SERIAL_PORTS": ["/dev/ttyACM0"]`).

- `src/proto/rh.c`: the protocol, written from RotorHazard's server-side code
  (`src/interface/serial_node.py` and `RHInterface.py`).
- `src/scan/lap.c`: crossing detection per seat, host-tested.
- A seat set to an unknown frequency (RotorHazard writes 1111 for "off") is
  left out of the scan plan.
- It is the boot default; see "Boot and host protocols" in
  [claude-firmware.md](claude-firmware.md) for switching and which text
  commands it allows.

## Scan settings and defaults

Built-in defaults: `FFT 64` (256 samples, always 4 segments; `CAPN` answers
`ERR rh_mode`), `METRICS RSSI`, no display spectrum, `MODE GROUP`,
`GAIN MANUAL 45` (as monitor mode). With R1–R6 a seat
updates every ~1.5 ms (~660 /s); R1–R8 every ~1.96 ms (~510 /s)
(`rh_check.py`'s `loop_time`, [RotorHazard.md](RotorHazard.md)).

RotorHazard's UI can't set receiver settings, so `CONFIG SAVE` stores the
gain, FFT, metric and LO plan as this mode's defaults (NVS blob `timer`,
version 1, `commands.c`); they are applied on every switch to this mode.
`CONFIG RESET` erases them. The blob's last byte held the level filter
(`LEVELFILTER MEDIAN|EMA`, removed 2026-11-29): it is saved as 0 and ignored
on load, so blobs saved with `EMA` still load.

## Levels

Levels are the `METRICS` byte codes in 0.25 dB steps, clamped to 1–254:

- RSSI: dBFS = code / 4 − 63.75. The range starts just below the ADC noise in
  the ±5 MHz window (noise levels per gain in [claude-rf.md](claude-rf.md)).
- SNR: dB = code / 4.

`METRICS RSSI|SNR` picks one and resets the seats' levels. EnterAt/ExitAt are
in the same codes (defaults before the server writes its own: 125 / 105,
−32.5 / −37.5 dBFS). The `LEVELS` frame's per-bin floor stays a 0.5 dB
spectrum code (code / 2 − 127.5): per-bin noise is below −63.75 dBFS.

## Detection

**Level filter:** a running median over the last 255 ms (at most 255
updates, so shorter above 1000 updates/s), as RotorHazard's own nodes use (255
samples at ~1 kHz). Nothing is reported for the first 255 ms after a reset.
It comes from a histogram of the level codes, with a timestamp every 8th
update. The seats are on the heap (~8 KB for 8). An EMA alternative
(`LEVELFILTER EMA`, FPVGateC5MK's median of 3 and 2.72 ms average) was
removed on 2026-11-29: its noisy levels overflowed the history (below) and
made double crossings.

**Crossing and pass:** a crossing runs from EnterAt until below ExitAt. The
pass is timed at the middle of the crossing's highest plateau: from its first
to its last update within `PLATEAU` codes of the peak (default 2, 0.5 dB),
across any dips in between.

- That is RotorHazard's node rule (`RssiNode.cpp`: first to last reading at
  the peak value until ExitAt) widened by the tolerance; `PLATEAU 0` is that
  rule exactly (the plateau code does not run then).
- Why: at 0.25 dB codes the exact peak level alone is often a few ms wide, so
  the pass followed whichever update of a broad top read highest (the
  suspected cause of >100 ms outliers against a camera, 2026-10-26;
  unconfirmed).
- Like RotorHazard's nodes, it bridges two humps that reach the plateau (a
  bounce off the gate, or a close approach away from it) and times the pass
  between them.
- Streaming, any crossing length: the first time at each level from peak − N
  up (`plat_first`, N + 1 timestamps per seat, shifted up as the peak rises)
  and the last update within N.

**History and the marshal page:** the server builds each seat's RSSI graph
from the peaks and nadirs the board queues (`READ_LAP_EXTREMUMS`, one per
poll, ~9.5 /s), saves it with the race, and its marshal page recalculates
laps from it whenever the marshal changes EnterAt/ExitAt, uses Auto Adjust or
taps the graph (`processRXData` in its `marshal.js`): a crossing from a point
above EnterAt to the first below ExitAt, timed at the middle of the first and
last points at its highest level. RotorHazard's nodes match it because they
time passes by that rule and keep the highest unsent peak and lowest unsent
nadir. `lap.c` makes the history give our pass time:

- Peaks and nadirs end on a 4-code (1 dB) reversal. A peak also starts with
  each crossing and ends with it, so each crossing has its own peaks and the
  nadir after it is below ExitAt, even with EnterAt − ExitAt under 1 dB.
- A crossing's peaks and nadirs are held (not sent) until it ends. Then its
  first and last peaks within `PLATEAU` codes of the peak are set to the peak
  level, the first from the plateau's first update and the last to its last
  update (a no-op at `PLATEAU 0`). The server's graph shows those humps up to
  0.5 dB high at their edges; dips and other humps inside stay as measured.
- The hold lasts at most 5 s (`LAP_HOLD_MS`; real passes at a low ExitAt
  reached 2.1 s in race 5, 2026-12-05). A longer crossing, e.g.
  EnterAt/ExitAt below a VTX that stays in range, sends what it holds then
  and the rest as measured, with no top set: RotorHazard's nodes send their
  history during a crossing too. Before 2026-12-05 the hold had no limit, and
  such a crossing sent nothing, so the server's saved graph was empty until
  the level dropped below ExitAt.
- The history after a reset starts with a nadir (a peak if the first
  level is at EnterAt), so the floor before the first crossing is sent.
- A steady level ends no peak or nadir (no 1 dB reversal). With nothing
  queued, the peak or nadir in progress is sent once it has lasted 1 s
  (`LAP_OPEN_REPORT_MS`), unless a crossing holds it, and the next one starts
  at the latest level: the floor between passes and after the last one, and
  a crossing past the hold, reach the server about once a second, each entry
  at a level the signal had. Before 2026-12-07 a quiet floor sent nothing
  until it moved 1 dB or the next crossing started, and a host-timeout reset
  then lost it: the marshal page merged the passes on either side
  ([claude-log.md](claude-log.md), issue #1).
- One queue of 16 alternating entries. When full it merges away its
  shallowest wiggle: an entry with its lesser neighbour (around a nadir the
  lower peak, around a peak the higher nadir; equal ones merge spans), never
  a crossing's top or the nadir after it, nor a held peak within the plateau.
  The old queues (8 peaks, 8 nadirs) dropped their oldest entry, crossing tops
  included.
- What still differs: a pass whose peak equals EnterAt counts live (≥) but not
  on the marshal page (>), as with RotorHazard's nodes; two passes within one
  server poll are one live lap (the node protocol reports the last pass) but
  two on the marshal page; and the pass time is whole ms (the first and last
  update's middle rounded down), the marshal page's the exact middle, so they
  differ by 0 or 0.5 ms.
- The server reads a seat's pass stats (`READ_LAP_PASS_STATS`), then its
  extremum (`READ_LAP_EXTREMUMS`), and times both answers by the second
  read. `rh.c` answers the extremum read from the board time of the pass
  stats read before it (`stats_ms`, if under 50 ms old), so both share one
  time. Measured separately (as RotorHazard's nodes do), the ms the board's
  clock can tick between the reads put the history 0 or 1 ms before the live
  passes (race 3: −1.0 to +0.5 ms).
- Measurements: [claude-log.md](claude-log.md), 2026-11-29.

**Frequency changes:** a change keeps the lap count (the server counts passes
by its change) and resets the seat, together with every seat already on that
frequency, when the scanner applies the new plan (`rh_plan_applied`). Seats on
one frequency (`MODE GROUP`) then get the same updates from the same point and
report identical passes. The server timestamps each seat by its own read
(read midpoint − ms since the pass, whole ms), so such seats still differ by
its read jitter and the ms rounding: ~2 ms per lap.

## Host timeout

With no RotorHazard command for 5 s (`HOST_TIMEOUT_US`, `rh.c`; our text
commands don't count) the scan stops (`running` 0 in `CONFIG?`) and the
status LED blinks; a second later the C5 goes idle. The next RotorHazard
command restarts it with the seats' levels reset (no levels for 255 ms; lap
count and last pass kept), and so does `PROTOCOL RH`, which starts a new 5 s
wait. `SCAN STOP` stops and idles at once.

Don't shorten it: a server's poll loop shares a process with its web server,
a stall is harmless while the scan runs (the pass waits for the next poll)
and loses passes once it stops, and a hidden web UI tab polls about once a
second. Monitor mode has no timeout.

## Checking against RotorHazard (`tools/rh_check.py`)

Runs RotorHazard's own node interface code (from `ref/RotorHazard`) against
the board: discovery, seats, polling, passes, comm errors.

- No VTX needed: thresholds inside the filtered noise make noise crossings.
  At manual gain 60 the seats sit at codes ~79–83, drifting with temperature;
  `--enter 82 --exit 82` gave ~4 passes/s (2026-10-23).
- `--freq <MHz>` puts every seat on one frequency and reports how far apart
  their pass and lap times are, from events 300 ms clear of others (noise
  passes closer than the 100 ms poll merge differently per seat). 60 s,
  8 seats: lap spread median 2 ms, max 2 ms (2 / 3 ms before same-frequency
  seats were reset together; 1 / 2 ms with µs lap times too, not kept).

## Testing rules

- A lap timer mode test needs a host polling, or the scan stops after 5 s.
- `PROTOCOL RH` applies the user's saved defaults, so after switching, *set*
  `MODE`, `FFT`, `GAIN` and `METRICS` to what the test needs.
  **Never `CONFIG SAVE` or `CONFIG RESET`.** Leave the settings as the test
  set them afterwards; there is no need to restore anything.
- RotorHazard's port open (DTR and RTS cleared, as `rh_check.py` does through
  its code) resets the C5, which boots with the saved defaults: settings sent
  before `rh_check.py` connects are lost. Give them to it instead:
  `--cmd "METRICS RSSI" --cmd "GAIN MANUAL 60"` (sent after discovery, on its
  own port; it stops on an `ERR` reply and refuses `CONFIG SAVE` and
  `CONFIG RESET`).
- Flight captures for tuning detection: `tools/lapcapture/` (usage in its
  `NOTES.md`).
