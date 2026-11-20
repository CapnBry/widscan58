# Tests

Overview in [../CLAUDE.md](../CLAUDE.md).

```sh
(cd firmware && pio test -e native)        # firmware host tests: radix-4 FFT vs a DFT, metrics, lap detection, LED colour
cd web
npm test                                   # parser/protocol unit tests
node e2e/headless.mjs --sim                # headless Chrome vs. the simulator
python3 ../tools/serial_bridge.py &        # then, against the real board:
node e2e/headless.mjs                      # writes screenshots + results.json to e2e-out/
python3 ../tools/vtxpower_test.py          # vtxpower.py against a simulated FC and meter
```

The e2e run covers both modes (switching through the menu) and recovery after
`REBOOT`. For RotorHazard compatibility, `tools/rh_check.py` (testing rules in
[claude-laptimer.md](claude-laptimer.md)).

## README screenshots

`images/` was taken with headless Chrome (puppeteer-core from
`web/node_modules`) at a 1600 px wide viewport, against the C5 through the
bridge and the local dev server. `images/webui.png` is the top 1370 px of the
full page; `images/channel-editor.png` is the `dialog.plan-dialog` element
after clicking Channels → Edit.
