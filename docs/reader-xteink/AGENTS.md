# reader-xteink agent guide

reader-xteink is a fork of CrossPoint Reader (ESP32 e-reader firmware) that becomes the Xteink X4 Pro
client of reader-hub. Read this file first.

## Fork rules

- Gabriel's way of working replaces upstream's process rules ("Human ownership", "Mandatory firmware
  handoff", integration on `develop`): subagents, one branch and one draft PR per task against `main`
  of `Crocmagnon/reader-xteink`, review fixes as separate commits, review then merge by the agent,
  hardware testing once the device is there.
- Any contribution to upstream (a PR to `crosspoint-reader/crosspoint-reader`) follows upstream's
  rules in full, process included. Never push to the `upstream` remote.
- Upstream's technical guidance (`.agents/rules/`, memory, HAL, UI) still applies.
- Keep the diff with upstream small. Our files: `dev/`, `mise.toml`, `docs/reader-xteink/`,
  `docs/superpowers/`; in upstream files only the top block of `AGENTS.md` (`CLAUDE.md` is a symlink to it), one simulator env
  appended to `platformio.ini`, and `.gitignore` lines. Do not touch `src/`, `lib/`, `freeink-sdk/`,
  `nix/`, `.agents/` for tooling.
- Repository prose is English.

## Commands

All via `mise run <task>`. PlatformIO runs inside upstream's Nix shell (`nix develop ./nix`); the first
run creates `.venv` and downloads the ESP32 toolchain into `.cache/platformio` (long, several minutes).

- `mise run build`: build the X4 Pro firmware (`pio run -e x4pro`) to `.pio/build/x4pro/firmware.bin`.
- `mise run pio -- <args>`: any pio command in that shell, e.g. `mise run pio -- --version`.
- `mise run shell -- <cmd>`: any command in that shell plus `dev/shell.nix` (gcc 14, SDL2, OpenSSL, curl);
  `pio` and the simulator tasks are built on it.

Any git or pio call that needs the toolchain shell must go through `mise run shell` (or `pio`, or a task
built on them): the FHS env has no host git, and the user's gitconfig rewrites https to ssh, which the env lacks
(the `shell` task, `mise.toml`, adds nixpkgs git and sets `GIT_CONFIG_GLOBAL=/dev/null`). Keep that prefix in
`mise.toml` only.

`CLAUDE.md` is a symlink to `AGENTS.md`: the fork's top block lives in `AGENTS.md`, and upstream merge
conflicts on it will show there.

Outputs (screenshots, logs) go to the git-ignored `dev/out/`; downloads to `.cache/`.

## Simulator

The host simulator ([crosspoint-simulator](https://github.com/crosspoint-reader/crosspoint-simulator),
pinned in `[env:simulator_x4pro]` of `platformio.ini`) compiles the firmware natively with an SDL2
display, X4 Pro profile, 480x800 portrait. The native toolchain comes from `dev/shell.nix`; no host
packages needed. The first build downloads the simulator library into `.pio/libdeps/`.

- `mise run sim-build`: build `.pio/build/simulator_x4pro/program` (about 1 min cold, the `sim` tasks
  run it first).
- `mise run sim`: open a window, SD card = fresh copy of `dev/sd/` in `dev/out/sim/window/sd`.
  Mouse = touch; keys: arrows, Enter, Escape (see the simulator README). Needs a display.
- `mise run sim-run dev/scenarios/<name>.txt`: headless (no display needed), exits with the
  program's status. Writes `dev/out/sim/<name>/log.txt` (serial log, including screen text),
  `shot-N.png` (PNG, converted from the simulator's BMP) and `sd/` (the SD card used, fresh from
  `dev/sd/` each run). On failure it prints the step that never completed, the log path, the last
  screenshot and the last screen text, and exits non-zero (a `WAIT` times out after 30 s; the whole
  scenario after 120 s).

Scenario file: one step per line, `<ms>:<STEP>`, `#` comments. Times are milliseconds since the last
matched `WAIT` (or process start), not since the previous line: `0:WAIT:x`, `300:SHOT`, `800:QUIT`. Steps between two WAITs need increasing times (`500:DOWN`, `800:DOWN`, `1100:ENTER`), else they run out of order.
Steps:

- Keys `BACK ENTER LEFT RIGHT UP DOWN POWER SLEEP HOME QUIT`, optional hold: `500:HOME:100`.
- Touch (logical pixels, origin top-left, 480 wide by 800 high in portrait): `TAP:x,y[,hold_ms]`,
  `SWIPE:x1,y1,x2,y2[,duration_ms]`. Example: `TAP:240,400` taps the screen centre; a left swipe to
  turn a page is `SWIPE:400,400,80,400,200`.
- `WAIT:<regex>`: block until a log line matches (no `;` in the regex). Lines logged since the last
  step count.
- `SHOT`: screenshot to `shot-N.png` (the wrapper numbers them). `SHOT:<path>` is passed as is (BMP).

Screen text: every display refresh prints `[SIM] SCREEN: <strings in reading order, separated by " | ">`
to the log. Wait for a screen with `WAIT:SCREEN: .*Settings`; read the current one with
`grep "\[SIM\] SCREEN" dev/out/sim/<name>/log.txt | tail -1`. Activity changes log
`Entering activity: <Name>` (`Home`, `FileBrowser`, ...). Checks pass or fail on these lines, never on
pixels; look at the PNG to see the screen.

Scenarios (`dev/scenarios/`):

- `boot.txt`: reach Home, screenshot.
- `fail.txt`: waits for a line that never comes, to see the failure report.
- `smoke.txt`: open the test EPUB from `dev/sd/`, turn a page, two screenshots.
- `opds.txt`: OPDS browser on the local catalogue.
- `readerhub-sync.txt`, `readerhub-token.txt`, `readerhub-cancel.txt`: reader-hub sync against reader-hub's local
  stack (`~/Projects/github.com/Crocmagnon/reader-hub/dev/stack/up.sh`). Source its `dev/stack/run/env` with
  `set -a` first: with `READER_HUB_URL` and `READER_HUB_TOKEN` set, `dev/sim.py` writes `/.reader-hub/config.json`
  and saves the simulator's Wi-Fi network in the run's SD (never in `dev/sd/`). `readerhub-token` wants a wrong
  `READER_HUB_TOKEN`; `readerhub-cancel` wants `READER_HUB_URL` pointing at `dev/slow_proxy.py <stack url>`, which
  holds each file download 3 s so Back lands during one.
- `readerhub-browse.txt`: the reader-hub screen's levels (top, group, collection), hold Confirm and touch long-press,
  mark read, open a document and back to the list, a sync sending the update, then the same document from Home's
  continue reading with Back going Home; with `SIM_LANGUAGE=FR`. It wants a group
  over the stack's `readeck` and `flux` libraries, made with a direct edit of the stack's database (no group in
  `up.sh`): `sqlite3 dev/stack/run/hub-state/reader-hub.db "INSERT INTO library_groups VALUES
  ('dev','articles',0,'Articles','','{}'); UPDATE libraries SET group_id='articles' WHERE id IN ('readeck','flux');"`
  from reader-hub's repository, and two documents not read in `readeck` (each run marks one read: add bookmarks with
  `dev/stack/stack.py readeck add "$ARTICLES_URL/orchard.html?copy=N"`).
- Positions and sleep (reader and sleep hooks), environment as `readerhub-sync`, without the group above:
  `readerhub-position.txt` (read into the second chapter of "Three Stories", Back queues `set_position`, Sync sends
  it); `readerhub-position-in.txt` (`SIM_SD_SEED` = the SD of `readerhub-position`, after another device moved the
  book on the server: a `POST /api/v1/sync` with the device token, a `set_position` whose `base_rev` and
  `prev_write_id` are the server's current ones; opening the book from Home lands there);
  `readerhub-finish.txt` (page to the end of an article, Home: `set_position` at 1.0 and `mark_read` queued);
  `readerhub-sleep.txt` (open Home's continue-reading book, turn a page, `SLEEP`: position queued, then the sleep
  sync runs or logs "not due") and `readerhub-sleep-resume.txt` (the same on an SD that slept in the book, which
  wakes into it). `dev/readerhub_age.py <sd> 7200` moves an SD's last sync two hours back, to make it due.
  `readerhub-sleep-budget.txt`: a fresh SD against `dev/slow_proxy.py <stack url> 70` with
  `CROSSPOINT_SIM_WAIT_TIMEOUT_MS=90000`: the sleep sync stops at its 60 s ceiling and records the files left.
  A key press during the sleep sync cannot be scripted with a WAIT after it: the simulator only advances its input
  script between the sync's stop checks and the device sleeps right after; read its log instead.

Environment of `sim-run`: `SIM_SD_SEED=<dir>` copies that directory as the SD instead of `dev/sd/` (e.g. the SD an
earlier run left in `dev/out/sim/<name>/sd`, to chain a sync after a cancelled one); `SIM_LANGUAGE=FR` writes a
`settings.json` selecting that UI language.

`mise run smoke-sim` runs `smoke` and `opds` and checks the catalogue request reached the host.
The wrapper takes a `prewait-N.png` screenshot before every `WAIT` (kept only on failure) and the failure
report points at the one of the failing `WAIT`. The simulator reads other settings from the environment
(`CROSSPOINT_SIM_*`, see its README in `.pio/libdeps/simulator_x4pro/simulator/`).

Network: every `sim-run` serves `dev/opds/` (static OPDS catalogue) with `python3 -m http.server` on
a free port, stopped afterwards, log in `dev/out/sim/<name>/opds-http.log`. The SD's
`.crosspoint/opds.json` (the OPDS server list) has `__OPDS_PORT__` in its URL, replaced by the wrapper
in the run's SD copy. The simulator's Wi-Fi is fake: opening the OPDS browser shows a network list,
`ENTER` on "Simulator WiFi (fake)" connects, then the HTTP request goes through the host's curl. `mise run sim` serves the catalogue the same way.
`dev/sd/test_page_render_benchmark.epub` is a copy of `test/epubs/test_page_render_benchmark.epub`; its
page count varies between runs (78 vs 82), so scenarios match `\d+` for totals.

## Emulator

[eink-qemu](https://github.com/serialx/eink-qemu) (QEMU with the X4 Pro board model) runs the real
`.pio/build/x4pro/firmware.bin`, not a host build: screen, SD, touch, timing and heap are the device's
(calibrated on a real X4 Pro). Pinned to release `0.9.3` in `dev/emu.py`; Linux x86_64 only. Wrapper:
`dev/emu.py` (Python stdlib, no host packages: the CLI makes the flash and SD images itself).

- `mise run emu-install`: download the CLI and xtensa softmmu archives and
  `eink-qemu-0.9.3-checksum.sha256` from the release to `.cache/eink-qemu/0.9.3/`, verify both archives
  against it, unpack to `unpacked/qemu/`. Idempotent. On a checksum mismatch it prints both hashes, exits
  non-zero and unpacks and runs nothing (every `emu*` task verifies first): it deletes the bad archive, so
  re-running downloads it again.
- `mise run emu`: SDL window (`depends` on `build`), flash from `.pio/build/x4pro/`, SD = fresh image of
  `dev/sd/` in `dev/out/emu/window/`. Click = touch, Up/Down arrows, `P` = Power. Needs a display.
- `mise run smoke-emu`: headless `dev/emu-steps/smoke.txt` (boot, file browser, open the EPUB, page 1,
  next page, page 2), about 10 s. Prints the emulated boot time (Home at about 3.0 s firmware time) and the
  free heap at each `heap:` step. Output in `dev/out/emu/smoke/`: `run/log.txt` (serial log), `run/shots/*.png`,
  `run/heaps/*.json`, `run/report.html`, `records.jsonl` (one JSON record per step); on failure also
  `run/fail/` (screen, heaps, last log lines) and a non-zero exit.
- `mise run emu-compare <base-build-dir>`: the same steps on a saved build (copy `.pio/build/x4pro/`
  before your change) and on the current one, side by side from identical cards, into
  `dev/out/emu/compare/run/compare.md` (boot time, guest time per `mark:` window, heaps, error lines, screenshot
  diffs in `diffs/`). Paste `compare.md` in a PR for a change's boot time, heap and screen impact. Compare
  against a copy of the unchanged build first to see the noise (a page-turn window moved by 10 % between two
  runs of the same binary).

Steps file: one eink-qemu step per line, `#` comments (`eink-qemu steps` lists them): `ready`,
`press:KEY`, `touch:X,Y`, `swipe:left`, `wait-log:REGEX`, `wait-screen`, `shot:NAME`, `heap:NAME`,
`mark:NAME`, `expect-log:REGEX`. Differences from the simulator:

- Keys on the X4 Pro are `up down power home` only; there is no Enter or Right. `touch:X,Y` (pixels of
  the 480x800 screenshots; Browse Files is at 240,346, the first file entry at 240,138) replaces ENTER and
  `press:down` replaces RIGHT (next page).
- No screen text in the log: waits match log lines (`Entering activity: FileBrowser`, `Page render`,
  `Progress saved: spine=0 offset=\d+ page=1`), then look at the PNG.
- `wait-log` only sees lines logged after the last action (`press`, `touch`, `ready`): put the waits in the
  order the lines come (`Page render` precedes `Progress saved`).
- `ready` waits for Home and the first `[MEM]` report (about 4 s host). The baseline log has one `[ERR]`
  (`[GYR] SDK IMU not found`), emulated board has no IMU.
- Wi-Fi/OPDS are not wired in `smoke-emu` (the simulator covers the network paths).

## Device

Not exercised on hardware yet (the X4 Pro has not arrived); the tasks are verified only for the "no device"
path. Wrapper: `dev/device.py`. It looks for an Espressif USB Serial/JTAG port (VID 303a, `/dev/ttyACM*`)
before calling pio or esptool; with none it exits non-zero with "no X4 Pro found on USB" and what to check.
`PORT=/dev/ttyACM1 mise run <task>` overrides the detection. On Linux the user may need the `dialout` (or
`uucp`) group.

- `mise run flash`: `pio run -e x4pro -t upload` on the detected port (builds first). Refuses unless a 16 MB
  `dev/out/device/flash-*.bin` exists (checked before device detection); `SKIP_BACKUP=1` overrides.
- `mise run monitor`: serial log (115200) to stdout and `dev/out/device/monitor.log` (appended), reopened
  when the board resets (DTR/RTS held low on open so the board is not reset). Runs until Ctrl-C; set `MONITOR_SECONDS=n` to bound it (agents must). The firmware
  is built with `CROSSPOINT_WAIT_FOR_USB_SERIAL`, so it waits for a serial client at boot. Pio's monitor
  needs a terminal; `scripts/debugging_monitor.py` needs matplotlib, which the toolchain shell lacks.
- `mise run backup-flash`: full 16 MB flash to `dev/out/device/flash-<YYYYMMDD-HHMMSS>.bin` through pio's esptool
  (not timed yet; depends on `build`, which makes pio fetch esptool; checks the size and deletes a partial file).

First time with the device:

1. Plug it in, wake it (Power). The default USB personality is Serial/JTAG; File Transfer > USB Drive
   exports the SD card as mass storage and reboots back to Serial/JTAG on exit. Flash and monitor need
   Serial/JTAG, not USB Drive.
2. `mise run backup-flash` first, before any flash, and keep the file out of the repository (`dev/out/` is
   git-ignored). Check its size is 16777216 bytes.
3. If the device does not show up on a different cable or port, it may be USB-locked (units from third-party
   stores, such as AliExpress; xteink.com units are not). The Xteink Unlocker at
   https://crosspointreader.com/#unlock-tool is needed first. Upstream's warning: only CrossPoint and
   CrossInk are officially supported by that tool; flashing any other firmware on a locked unit may
   permanently brick it or leave it stuck with no recovery path (once re-locked, only OTA is left, and a
   firmware without OTA has no way out). Ask the owner before using the unlocker with this fork.
4. `mise run flash`, then `mise run monitor` to watch the boot.

Going back: stock or previous firmware from the backup, in the toolchain shell:
`mise run shell -- .venv/bin/python .cache/platformio/packages/tool-esptoolpy/esptool.py --chip esp32s3
--port /dev/ttyACM0 --baud 921600 write_flash 0 dev/out/device/flash-<timestamp>.bin` (an example: adjust the port and the file; this rewrites the whole
flash, bootloader and partitions included). To reinstall an official CrossPoint release instead, use the web
flasher at https://crosspointreader.com/#flash-tools.

Screenshots and input on the device (touch, keys) need a debug command designed in a later milestone; for
now use the simulator and the emulator for those.

## Merging upstream

On a branch from `main`: `git fetch upstream && git merge upstream/develop`, resolve conflicts, run
`mise run build`, open a PR against `main`.
