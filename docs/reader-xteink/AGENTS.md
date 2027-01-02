# reader-xteink agent guide

reader-xteink is a fork of CrossPoint Reader (ESP32 e-reader firmware) that becomes the Xteink X4 Pro
client of reader-hub. Read this file first.

Cross-repository tracking of the reader-hub ecosystem (deployments, permissions, open threads): [reader-hub `docs/plans/ecosystem.md`](https://github.com/Crocmagnon/reader-hub/blob/main/docs/plans/ecosystem.md).

## Fork rules

- Gabriel's way of working replaces upstream's process rules ("Human ownership", "Mandatory firmware
  handoff", integration on `develop`): subagents, one branch and one draft PR per task against `main`
  of `Crocmagnon/reader-xteink`, review fixes as separate commits, review then merge by the agent,
  a test on the X4 Pro for what the tools cannot check ("Merging", below), with Gabriel's agreement for each flash.
- Explicit exception to upstream's "Human ownership" ("Creating/amending local commits requires explicit human
  approval", "Push only on an explicit human instruction to push", "Never open or close a PR", "The human must
  write PR descriptions", "Hardware testing ... is required before a PR is opened") and to
  `.agents/rules/git-workflow.md` (push on explicit request to a destination given by the human, otherwise the
  `fork` remote; local commit on approval): on this fork, agents create commits, push their own branches to
  `origin` (`Crocmagnon/reader-xteink`) and open draft PRs against `main` without asking, and write a short factual
  PR description. A draft PR needs no device test. Never push to `upstream`, never `--force` (only
  `--force-with-lease`), never push to `main` directly: the one exception is the merge-commit fast-forward of
  "Merging upstream", which needs Gabriel's explicit order. Flashing a device needs Gabriel's agreement. Version tags need Gabriel's explicit order.
- Merging: the main session merges the PRs it opened without asking, never a subagent it spawned, after a passing
  independent review on the PR's head and green CI and, when the PR needs one (next point), Gabriel's test on the X4
  Pro. Green CI includes the reader-hub scenarios: their `e2e` job has finished green on the reviewed head, and is
  skipped only on a documentation-only PR.
  `gh pr merge <n> --repo Crocmagnon/reader-xteink --squash --match-head-commit <head sha>`, where `<head sha>` is the reviewed SHA. Gabriel does not
  read this fork's code: the report says exactly what was verified and what was not.
- What the tools can check is not tried on the X4 Pro: the host tests, the simulator's scenarios, and eink-qemu run by
  the session. Add the missing test or scenario rather than ask for a device test. A PR needs one when it changes what
  runs on the device, or the device tooling, and any of these holds: it touches what the tools do not run or see (how
  something looks on the e-ink screen, real Wi-Fi, HTTPS to production, real sleep and wake, power, battery, USB,
  drivers, HAL and `freeink-sdk/`, flashing); it changes the allocations or the flash use of a path (memory); it changes
  how fast something feels; or no test or scenario fails without it and passes with it. The device test covers only
  those points; docs and plans need none. This holds once `e2e` is a required check of `main`; until then every PR
  that changes what runs on the device, or the device tooling, needs the device test. Why: `decisions/2026-12-31-device-tests-only-what-tools-miss.md`.
- Merging a GitHub stack: `gh stack merge <stack number> --squash --yes`, as `gh pr merge` refuses a stacked PR.
  `gh stack merge` refuses the whole stack while any PR has a cancelled `e2e` run on its head, even beside a green one
  and with `gh pr checks` all green; pushing a stack can start the workflow twice and cancel one. List them for each
  PR with `gh run list --repo Crocmagnon/reader-xteink --workflow reader-xteink-e2e.yml --commit <full head sha> --status cancelled`;
  once the PR's other run has finished (a rerun would cancel it), `gh run rerun <id>` and wait for it. There is no
  `--match-head-commit`: compare the heads with the reviewed SHAs just before.
- In each clone run `gh repo set-default Crocmagnon/reader-xteink`: without it `gh pr create` targets upstream
  (`crosspoint-reader/crosspoint-reader`).
- Any contribution to upstream (a PR to `crosspoint-reader/crosspoint-reader`) follows upstream's
  rules in full, process included. Never push to the `upstream` remote.
- Upstream's technical guidance (`.agents/rules/`, memory, HAL, UI) still applies.
- Keep the diff with upstream small. Our files: `dev/`, `mise.toml`, `docs/reader-xteink/`,
  `docs/superpowers/`, `renovate.json`, `.github/workflows/reader-xteink-release.yml` and `reader-xteink-e2e.yml`; in upstream files only the top block of `AGENTS.md` (`CLAUDE.md` is a symlink to it), a few lines of
  `platformio.ini` (below), and `.gitignore` lines. In `platformio.ini`: the `[env:simulator_x4pro]` and
  `[reader_xteink_slim]` sections appended at the end, and `extends = base, reader_xteink_slim` in `[env:x4pro]` and
  `[env:x4pro-gh_release]`: these two envs leave out the Bluetooth page turner, the Dessen apps and every interface
  language but French and English (`docs/reader-xteink/decisions/2026-12-30-slim-fork-over-hard-fork.md`), and load
  `dev/faster_scons.py` (`docs/reader-xteink/decisions/2026-12-30-faster-noop-build.md`). By
  exception in `lib/`, the guard of `bleturner::begin()` for a build without the radio
  (`lib/BlePageTurner/src/Runtime.cpp`) and its test (`lib/BlePageTurner/test/NoRadioTest.cpp`). Also ours, by exception
  (`docs/reader-xteink/decisions/2026-12-19-fork-identity-files.md`): `README.md` (rewritten),
  `.github/FUNDING.yml`, `.github/ISSUE_TEMPLATE/` and `.github/PULL_REQUEST_TEMPLATE.md` (deleted), and the build matrix of `.github/workflows/ci.yml` (the single `x4pro` entry). Also ours in `ci.yml`
  (`docs/reader-xteink/decisions/2026-12-19-ci-build-cache.md`): the `push` trigger on `main`, the `Cache PlatformIO
  build output` step, and the digest-pinned `uses:` lines. Also
  (`docs/reader-xteink/decisions/2026-12-30-faster-ci-checks.md`): the pinned `pip install clang-format` step and the
  path it removes from `Run clang-format`, the `unit-tests` job's ccache `env`, package, `Cache compiled objects`
  step and `ccache --show-stats`, and the `cppcheck` job's `Set up the cppcheck result cache` and `Cache cppcheck
  results` steps, and the `unit-tests` job's `Check that every simulator scenario is run` and `Check that every visible text is
  translated in French` steps. In `lib/I18n/translations/`: the fork's `STR_RH_*`, `STR_READER_HUB` and
  `STR_SELECTION_LOOKUP` keys, the French of the texts the X4 Pro shows, and « surlignage » where upstream's French
  says « extrait ». Do not touch `src/`, `lib/`, `freeink-sdk/`,
  `nix/`, `.agents/` for tooling.
- Repository prose is English. Measurements (memory, TLS): `docs/reader-xteink/benchmarks.md`.
- CI (`CI (build)`: clang-format, cppcheck, the X4 Pro build, unit tests) runs on every PR and on push to `main`,
  and must be green. The build job caches its compile output (`.pio/build` and the SCons signatures in
  `.cache/.sconsign*.dblite`), so a warm build takes about a minute; a change to `platformio.ini` or an added or
  removed source file rebuilds everything once. The unit tests compile through ccache, and cppcheck keeps its per-file
  results: a PR reanalyses the files whose code, headers included, changed; a push to `main` analyses everything.
  A change to `platformio.ini`, or to a suppression comment in a header, reanalyses everything. PR titles
  are Conventional Commits (`ci: ...`, `feat: ...`). Upstream's `PR Formatting`, `Compile Release`, `Compile
  Release Candidate`, `Build & Publish SD Card Fonts` and `PR firmware links` workflows are disabled on the fork
  (`gh workflow disable`); a merge from upstream does not re-enable them.
- `reader-hub scenarios (simulator)` (`reader-xteink-e2e.yml`) runs `dev/e2e_readerhub.py` on every PR that changes
  more than documentation, and on push to `main`, against reader-hub's `main`, whose commit its log shows.
  reader-hub's PRs call the same workflow (`workflow_call`) to test their branch against this fork's `main`. Six
  groups at once on GitHub's runner; the job's summary gives the memory used. On failure the logs, `sync.log` and
  screenshots are the `reader-xteink-e2e-<attempt>` artifact. It is not one of `test-status`'s jobs: the ruleset
  requires it by its own name, `e2e`.
  Before the scenarios it plays reader-hub's shared sync cases (`test/reader_hub/SharedCasesTest.cpp`, in the host
  target `ReaderHubTest`); that test is skipped unless `READER_HUB_REPO` names a reader-hub checkout.
- Renovate (`renovate.json`) updates, monthly, the actions of `ci.yml`, `reader-xteink-release.yml` and `reader-xteink-e2e.yml` and the tool versions they pin; actions are pinned by commit digest (the version in a comment). Nothing else: among others, the exact versions (`==` or a tag) in their `pip install` commands are updated by hand: PlatformIO Core (pioarduino's, in the three files: keep them the same), `clang-format` in `ci.yml`, `pillow` in `reader-xteink-e2e.yml`.

## Hidden features

The fork hides what Gabriel does not use; the code stays. `src/readerhub/HiddenFeatures.h` lists it, one constant per
feature, read by one-line hooks in upstream files: setting a constant to `false` brings the feature back.

- KOReader Sync and CrossPoint Sync: no settings row, no "Sync progress" in the reader menu or toolbar, no Home key
  action. OPDS and Plugins: no settings row, no Home entry. Library: no Home entry or cover grid tab, the cover grid
  is not filled from it, no settings section (its two rows about recent and finished books are under System). The
  vocabulary setting.
- File transfer opens USB Drive directly: no web server, Calibre or hotspot, hence no web settings UI.
- A value saved earlier stays on the card and does nothing: a Home key gesture set to KOReader Sync shows "Ignore";
  a long press or power button set to it does nothing; KOReader's sync at sleep does not run; vocabulary lookups are
  not recorded; plugins on the card do not run and have no Home entry; a saved OPDS server is not offered. The Cover
  Grid theme stays.

## Dictionary per book language

An EPUB's reader menu, list or toolbar ("Plus"), has "Dictionary" when the book has a `dc:language` and the card a
dictionary: "Global setting" (Settings, Reader, Dictionary), then the card's dictionaries. The row shows the one a
lookup uses. The choice is kept for the language's primary subtag, lower case (`fr-FR` and `FR` are `fr`), in
`/.reader-hub/dictionaries`, one `<language>\t<folder>` line each, written only when it changes; "Global setting"
removes the line. A saved dictionary that is no longer on the card is kept, and the global setting applies meanwhile.
A book without a language has no entry: the global setting applies. `und`, `mul` and `zxx` count as no language
(reader-hub writes `und` in an article whose language it does not know). Of several `dc:language`, the first non-empty
one is the book's. No dictionary's language is guessed. Each resolution logs
`[RHUB] dictionary '<folder>' for language '<language>': saved choice | global setting | ...`.
Pure rules: `lib/ReaderHub/DictionaryChoice.cpp`; card and menu: `src/readerhub/BookDictionary.cpp`, read by one-line
hooks in upstream files. Works for any EPUB, reader-hub's or not.

## Commands

All via `mise run <task>`. PlatformIO runs inside upstream's Nix shell (`nix develop ./nix`); the first
run creates `.venv` and downloads the ESP32 toolchain into `.cache/platformio` (long, several minutes).

- `mise run build`: build the X4 Pro firmware (`pio run -e x4pro`) to `.pio/build/x4pro/firmware.bin`.
- `mise run pio -- <args>`: any pio command in that shell, e.g. `mise run pio -- --version`.
- `mise run shell -- <cmd>`: any command in that shell plus `dev/shell.nix` (gcc, SDL2, OpenSSL, curl);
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
packages needed. The first build downloads the simulator library into `.pio/libdeps/`. `dev/sim_compat.py` adds
to that copy the HAL calls upstream firmware uses and the pinned simulator lacks; when a merge from upstream
breaks the simulator build on a missing HAL member, add it there, and drop what a newer simulator pin covers.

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
  input (key, touch, sleep) count: its press, not its release (the simulator's `HalGPIO.cpp`). A `0:` WAIT written after timed steps is polled from the previous WAIT on, while
  they run: give it a later time when only what follows them may match it.
- `SHOT`: screenshot to `shot-N.png` (the wrapper numbers them). `SHOT:<path>` is passed as is (BMP).

Screen text: every display refresh prints `[SIM] SCREEN: <strings in reading order, separated by " | ">`
to the log. Wait for a screen with `WAIT:SCREEN: .*Settings`; read the current one with
`grep "\[SIM\] SCREEN" dev/out/sim/<name>/log.txt | tail -1`. Activity changes log
`Entering activity: <Name>` (`Home`, `FileBrowser`, ...). Checks pass or fail on these lines, never on
pixels; look at the PNG to see the screen.

Scenarios (`dev/scenarios/`):

- `fail.txt`: waits for a line that never comes, to see the failure report.
- `smoke.txt`: open the test EPUB from `dev/sd/`, turn a page, two screenshots.
- `footnotes.txt`: the footnote popup; run it with `mise run sim-footnotes` (a seed SD of `dev/sd/` plus `footnotes.epub`
  made by `dev/make_footnotes_epub.py`, needs Pillow; the book is not kept in `dev/sd/`): a note in
  another file, in the same file, a long one paged by swipe and button, one with an image, an endnote, an ordinary link
  that still jumps, a note without markup, the hidden notes page, and a lone number that jumps although its target
  links back.
- `dictionaries.txt`, `dictionaries-toolbar.txt`: the dictionary per book language, list menu then toolbar; run them
  with `mise run sim-dictionaries`, whose seed SDs (`dev/make_dictionaries_sd.py`, not kept in `dev/sd/`) hold two
  French books, an English one and two dictionaries defining the same word; the French one's `.syn` also makes it a
  form of a second headword, whose card follows the word's own. The second French book writes it elided (l’nova),
  so its lookup goes behind the apostrophe. List menu, the English dictionary being
  the global setting: choose the French one in a French book and look the word up, reopen it, open the other French
  book, then the English one (global setting), then go back to the global setting. Toolbar, no global setting:
  choosing a dictionary brings "Look Up", used at once.
- `menus.txt`: walk the menus that lost an entry (Home, settings, Home key actions) and match each one's screen text,
  so that a hidden entry coming back fails it; then a screenshot of the reader's toolbar.
- `usb-drive.txt`: File Transfer goes straight to USB Drive.
- `plugin-on-card.txt`: a plugin left on the card does not run; run it with `mise run sim-plugins` (a seed SD of
  `dev/sd/` plus `dev/plugin-sd/`), which fails on any plugin line in the log or a changed event queue.
- `readerhub-book-*.txt`: the sync from an open book, at wake and its question, run by `mise run e2e-readerhub` (see
  "reader-hub client" below).
- The other `readerhub-*.txt` run against reader-hub's local stack, through `mise run e2e-readerhub` (see "reader-hub
  client" below). To run one by hand, start the stack (`~/Projects/github.com/Crocmagnon/reader-hub/dev/stack/up.sh`)
  and source its `dev/stack/run/env` with `set -a` first: with `READER_HUB_URL` and `READER_HUB_TOKEN` set, `dev/sim.py`
  writes `/.reader-hub/config.json` and saves the simulator's Wi-Fi network in the run's SD (never in `dev/sd/`).
- `readerhub-token.txt` (`READER_HUB_TOKEN` wrong: refused, nothing downloaded), `readerhub-cancel.txt`
  (`READER_HUB_URL` on `dev/slow_proxy.py <stack url>`, which holds each file download 3 s so Back lands during one:
  Back goes Home and the background sync goes on; it also checks the download progress is drawn).
- Background sync, `SIM_LANGUAGE=FR` and `READER_HUB_URL` on `dev/slow_proxy.py <stack url>`, fresh SD:
  `readerhub-open-during-sync.txt` (open a document listed while another downloads: the reader opens, the sync
  stops, back on the list a sync starts again and gets the rest; `mise run e2e-readerhub` runs it and checks the
  first page comes within 1 s of the tap), `readerhub-sleep-during-sync.txt` (`SLEEP` during a download: the
  worker is stopped and joined, then the sleep sync and deep sleep). `readerhub-slow-request.txt` wants the
  proxy's `sync` mode (the sync request held 15 s): the counter shows from 10 s, redrawn every 2 s.
- `highlight-delete.txt`: a long press on a highlighted word opens the selection with Delete, and deletes nothing by
  itself.
- `readerhub-annotations.txt`: highlights and bookmarks across a new version of a document, run by
  `mise run e2e-readerhub book-annotations`.
- `readerhub-browse.txt`: the reader-hub screen's header (Sync, Search) and bar (Library and Collection dropdowns, their
  "All" entries), an ungrouped collection and a group's, hold Confirm and touch long-press, open a document
  and back to the list, a search typed on the touch keyboard (open a result, Back to the results, Back out; a title of
  another collection, not found from a collection and found from every document), mark
  read and the automatic sync that sends the update (a Sync tap during it), then the same document from Home's
  continue reading with Back going Home; with `SIM_LANGUAGE=FR`. That sync runs while it browses: it wants
  `READER_HUB_URL` on `dev/slow_proxy.py <stack url> sync`, and a group over the stack's `readeck` and `flux`
  libraries: `mise run e2e-readerhub` makes both (reader-hub's `dev/stack/stack.py hub group`), runs the scenario
  and puts the server back.
- Automatic syncs and the Wi-Fi position, run by `mise run e2e-readerhub`, which also checks each run's `sync.log`
  (`dev/e2e_readerhub.py`'s `triggers()` and `wifi()`); environment as above with `SIM_LANGUAGE=FR`; a
  "seeded" SD is a copy of `dev/sd/` with `/.reader-hub/settings.json` added, passed as `SIM_SD_SEED`:
  `readerhub-triggers.txt` (fresh SD, `READER_HUB_URL` on `dev/slow_proxy.py <stack url> sync`: entering the screen
  syncs, so does Back from a document; Sync then a mark during that sync make one more pass, manual, that sends it;
  a pass asked before a book opens does not start; it leaves a document marked on the server), `readerhub-pause.txt`
  (`CROSSPOINT_SIM_WIFI_CONNECT=fail`: one automatic attempt, then `En pause`; entering again tries no join; Sync
  joins again), `readerhub-wifi-off.txt` (seeded `{"wifi": "off", "wifi-idle-off": 0.05}`: entering joins nothing,
  `Wi-Fi éteint`; Sync joins; once the radio is off, the sleep sync is skipped before any hub work),
  `readerhub-wifi-popup.txt` (fresh SD: the indicator, the three positions from its popup, `settings.json` written
  once per change), `readerhub-always-off.txt` (seeded `{"wifi": "always"}`, `CROSSPOINT_SIM_WIFI_CONNECT=fail`:
  Éteint during the boot join stops it within 1 s, then the radio goes off),
  `readerhub-idle-off.txt` (seeded `{"wifi": "on-demand", "wifi-idle-off": 0.05}`: the radio the entry's sync
  switched on goes off about 3 s after it, checked from the log's timestamps).
- `readerhub-e2e.txt`, `readerhub-list-progress.txt`, `readerhub-mark-new.txt`, `readerhub-e2e-read.txt`,
  `readerhub-offline.txt`: the end-to-end journey, run by
  `mise run e2e-readerhub` (see "reader-hub client" below).
- Positions and sleep (reader and sleep hooks), environment as above, without the group above:
  `readerhub-position.txt` (read into the second chapter of "Three Stories", Back queues `set_position`, Sync sends
  it); `readerhub-position-in.txt` (`SIM_SD_SEED` = the SD of `readerhub-position`, after another device moved the
  book on the server: a `POST /api/v1/sync` with the device token, a `set_position` whose `base_rev` and
  `prev_write_id` are the server's current ones; opening the book from Home lands there);
  `readerhub-finish.txt` (page to the end of an article, Home: `set_position` at 1.0 and `mark_read` queued);
  `readerhub-sleep.txt` (open Home's continue-reading book, turn a page, `SLEEP`: position queued, then the sleep sync
  runs, short if nothing else makes it due), `readerhub-sleep-paused.txt` (`SIM_SD_SEED` = the SD of `readerhub-e2e`,
  `SIM_LANGUAGE=FR`, `CROSSPOINT_SIM_WIFI_CONNECT=fail`: after the reader-hub screen's sync paused the automatic ones,
  the queued position starts no sleep sync and the sleep screen says "En pause · 1 en attente") and `readerhub-sleep-resume.txt` (`readerhub-sleep.txt` again, on an
  SD that slept in the book, which wakes into it; `readerhub-sleep-cut.txt` turns three pages for a sleep sync cut after the
  server took them).
  `dev/readerhub_age.py <sd> 7200` moves an SD's last sync two hours back, to make it due.
  `readerhub-sleep-budget.txt`: a fresh SD against `dev/slow_proxy.py <stack url> 70` with
  `CROSSPOINT_SIM_WAIT_TIMEOUT_MS=90000`: the sleep sync stops at its 60 s ceiling and records the files left.
  A key press during the sleep sync cannot be scripted with a WAIT after it: the simulator only advances its input
  script between the sync's stop checks and the device sleeps right after; read its log instead.

- `ota-check.txt`, `ota-uptodate.txt`, `ota-unconfigured.txt`: Settings, System, Check for updates (reader-hub is the
  update source, `src/readerhub/FirmwareUpdater.cpp`), with `SIM_LANGUAGE=FR`. `ota-check` wants the stack started with
  `FIRMWARE_RELEASE_DIR` holding a dummy `2099.1.1` release (reader-hub's `dev/stack/README.md`) and reaches the
  offer screen with the size; `ota-uptodate` wants the stack started without it (the endpoint answers 404);
  `ota-unconfigured` wants `READER_HUB_URL` unset (the failure screen shows the configuration hint). The `ota` group
  of `mise run e2e-readerhub` runs the three. `readerhub-ota-refused.txt` wants `READER_HUB_URL` on
  `dev/slow_proxy.py <stack url> firmware <status>`: the `offline` group runs it for 503, 502 and 500 and checks each
  text.
- `readerhub-file-missing.txt` (fresh SD, `SIM_LANGUAGE=FR`, `READER_HUB_URL` on `dev/slow_proxy.py <stack url>
  missing`, which answers 404 to one file): "1 à télécharger" and the update check still runs. In the `offline` group.

Environment of `sim-run`: `SIM_SD_SEED=<dir>` copies that directory as the SD instead of `dev/sd/` (e.g. the SD an
earlier run left in `dev/out/sim/<name>/sd`, to chain a sync after a cancelled one); `SIM_LANGUAGE=FR` writes a
`settings.json` selecting that UI language.

`mise run check-french` (CI runs it too, job `unit-tests`) fails on a key of `english.yaml` missing in `french.yaml`,
which would show in English. Translate it, or list it in `NOT_NEEDED` of `dev/test_french.py` under the reason it cannot
be seen on the X4 Pro; bringing a hidden feature back means translating its keys. The French words are reader-kobo's.
It checks only that the key is there: an English value copied into `french.yaml` passes, and so does a text written in
the code. Two screens keep such English texts, to stay close to upstream: About (`AboutActivity.cpp`, the same in every
language on purpose, for support) and the error messages of the font browser (`FontDownloadActivity.cpp`).

`mise run smoke-sim` runs `smoke`, `menus`, `usb-drive`, `highlight-delete` and `sim-plugins`. These tasks,
`sim-footnotes` and `sim-dictionaries` are `dev/e2e_noserver.py`, which CI runs whole as the `no-server` group of
`dev/e2e_readerhub.py` (no reader-hub stack): a new scenario that needs no server goes there.

`mise run check-scenarios` (CI runs it too, job `unit-tests`) fails on a scenario that nothing runs, `fail` apart: name
it as `scenarios/<name>.txt` in the `run` of a `mise.toml` task or in a function of `dev/e2e_*.py` that `GROUPS` or a
task's script leads to. There, a `readerhub-*` scenario may be named alone, in quotes.
The wrapper takes a `prewait-N.png` screenshot before every `WAIT` (kept only on failure) and the failure
report points at the one of the failing `WAIT`. The simulator reads other settings from the environment
(`CROSSPOINT_SIM_*`, see its README in `.pio/libdeps/simulator_x4pro/simulator/`).

Network: the simulator's Wi-Fi is fake: a network list shows, `ENTER` on "Simulator WiFi (fake)" connects, then
HTTP requests go through the host's curl.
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
- `mise run emu-small-images`: `dev/emu-steps/small-images.txt` on a book made by `dev/make_small_images_epub.py`: a
  page whose images are all at most 64 px high (`Page::hasLargeImages()`) turns with the text waveform, a page with a
  larger one with the image waveform; the log's `Wait complete` lines give each page's refreshes.
- `mise run emu-highlights`: `dev/emu-steps/highlights.txt` on a book and saved highlights made by
  `dev/make_highlights_epub.py`: a highlighted paragraph on a page without an image, with a small one and with a large
  one (absolute grayscale, which redraws the whole page). Check the highlight on the three screenshots.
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
- Wi-Fi/OPDS are not wired in `smoke-emu`. `mise run emu-readerhub` runs reader-hub's journey with Wi-Fi (see
  "reader-hub client"): `dev/emu.py smoke` takes `EMU_SD_SEED=<dir>` (the card's content instead of `dev/sd/`) and,
  with `READER_HUB_URL` and `READER_HUB_TOKEN` set, writes `/.reader-hub/config.json` and the saved network
  `PICSimLabWifi`, and runs with `--wifi --rtc now`. The guest reaches the host's `127.0.0.1` at `10.0.2.2`
  (eink-qemu's NAT).
- eink-qemu 0.9.3's Wi-Fi model writes received frames (the fake AP's beacons, every 0.5 s) into the RX buffers the
  driver gave it, even after Wi-Fi was turned off and those buffers freed (`hw/misc/esp32s3_wifi.c`,
  `Esp32_sendFrame`): after any Wi-Fi off the heap breaks within seconds (asserts in `tlsf`, `LoadProhibited` in
  `free`). Keeping Wi-Fi on avoids it; joining then turning Wi-Fi off with no request reproduces it. So steps files
  put a sync last, and anything to read after a sync starts from a card a simulator run made.

## reader-hub client

The X4 Pro client of reader-hub: `lib/ReaderHub/` (protocol core, host-tested in `test/reader_hub*/`) and
`src/readerhub/` (SD storage, sync runner, the reader-hub screen, reader and sleep hooks). Design:
`docs/superpowers/specs/2026-12-01-reader-hub-client-design.md`.

Configuration: `/.reader-hub/config.json` on the SD card, `{"url": "https://reader-hub.example", "token": "..."}`
(`http://` is accepted as written, for local tests). The token is a device token: in reader-hub's web UI,
Configuration, Ajouter une liseuse, client CrossPoint; the page shows it once. Copy the file over USB (File Transfer)
or with a card reader: the web server, plugins and Dessen apps cannot read or write it
(`src/network/ProtectedPaths.h`). The sync joins a Wi-Fi network already saved on the device (Settings, Wi-Fi). Files
live next to it: `<document-id>-<version>.epub` and `state.bin`.

New version of a document: its highlights and bookmarks, kept per file path, are carried to the new file before the
old one is removed (`src/readerhub/Annotations.cpp`; log `N highlights and M bookmarks carried to …`). A new version
without highlights takes the store by a rename; one already annotated gets copies, one card write each. If they cannot
be (`annotations NOT carried to …`), the old file stays and the next sync tries again. Highlights may sit a little off
in a text that changed much. A document that leaves the manifest still loses its highlights.

Home key: Settings, Controls, Home button gestures offers reader-hub for Tap, Double Tap and Long Press
(`readerhub::homeKeyAction`, called from `ActivityManager::loop`). It opens the reader-hub screen from any screen,
the list and view a document was opened from when it was (as Back from the reader); on the reader-hub screen it
goes Home. The default Tap stays Home.

View: the reader-hub screen reopens on the library or collection shown last, after a restart too. Its group and
collection ids are in `/.reader-hub/view` (one per line, written when the view changes). On entering, a view with no
document in the manifest (removed, renamed to a new id, or emptied by the server) gives way to its group, then to
every document (`lib/ReaderHub/View.cpp`). A view whose documents are not downloaded yet is kept, and so is any view
while the card has no document at all.

Wake: a device that slept on the reader-hub screen wakes on it, without the sync of entering it (none starts at boot).
The sleep path writes `/.reader-hub/wake-screen` and removes it when sleeping elsewhere; the boot reads and removes it
(`readerhub::noteSleepScreen` and `openOnWake`). Holding Back at the wake goes Home, as for a book.

Wi-Fi and syncs (design: `docs/superpowers/specs/2026-12-02-sync-wifi-design.md`). Outside upstream's network screens,
the radio belongs to the Wi-Fi manager (`src/readerhub/WifiManager.cpp`, its rules host-tested in
`lib/ReaderHub/WifiPolicy.h`). It has three positions, chosen from the Wi-Fi indicator on the reader-hub screen and kept
in `/.reader-hub/settings.json` (`{"wifi": "on-demand", "wifi-idle-off": 3.0}`, the delay in minutes): `always` (joins
at boot and whenever the radio is found off), `on-demand` (the default: a sync switches it on) and `off` (only Sync
switches it on). A radio the manager switched on goes off after the idle delay without a sync (not in `always`), at
sleep and when the USB drive is shown. An automatic sync that finds no network pauses the automatic syncs (`En pause` on
the status line) until a manual sync, a join, a connection made by another screen, a change of position, a power loss,
or for 4 h by the wall clock, sleep included: the next automatic trigger then tries again (`automatic syncs resumed: 4 h
passed`), and a new failure pauses for another 4 h. Nothing wakes the device for it. The pause survives deep sleep. Syncs run on a worker task (`src/readerhub/SyncWorker.cpp`), started by Sync and by the
reader-hub screen's triggers (entering it, back from a document, mark read or unread); the sleep sync runs in the sleep
path. It is due (`sleepSyncKind`, design: `docs/superpowers/specs/2026-12-28-sync-open-book-design.md`) when the last
complete sync is an hour old, when files are left to download, or when an update or a link to save waits. Due for that
last reason only, it is short: no download, 20 s at most, Wi-Fi join included; else it downloads and stops at 60 s. 20 s
spent still joining count as no network. An update is marked sent, and the mark saved, before its request: a sync cut
after the server took it does not let a later position replace it. The log line and `sync.log` say why it was due (`sync
sleep (queue, no downloads)`, `(files)`, `(age)`). Each sync, each switch on or off and each pause change is a line of
`/.reader-hub/sync.log` (local time), as are the causes of a failure (the HTTP code of the request or of a download), a
skipped sleep sync that leaves something to send (`sync sleep skipped: …`), a skipped wake or opening sync and the firmware
update's check and install; past 64 KB it is renamed `sync.log.1`, replacing the older one.

A file reader-hub answers without giving (an error status such as 404, or a whole body that is not the file) does not
fail the sync (`answeredWithoutTheFile`): it ends `ok`, the status line says "Synchronisé à …, n à télécharger" (the
sleep band, "Synchronisé à …" only), the update check runs, and the cause is in `sync.log`. The file is asked again by
the next sync that downloads, and the sleep sync's rules for files left apply. It still fails with a lost or cut
connection, a refused token or a card that does not take the file, even if the other files came.

Daily update check: after a successful sync with no book open (not the sleep sync), when the last check is 24 h old or
the clock went back since, the worker asks reader-hub for the board's firmware (`src/readerhub/FirmwareNotice.cpp`),
and the reader-hub screen's status line starts with "màj · " while the offer is newer than the running version. The
install stays manual, in Settings; a check from there is immediate and dates the next automatic one. A failed check
counts too, except a 503 (reader-hub still fetching the release): the next sync asks again.
`/.reader-hub/firmware-check` keeps the date, the offer and the last version installed: running an older one since
means a rollback, and that version is not announced again.

Sync band (design: `docs/superpowers/specs/2026-12-29-sync-banner-design.md`): the notices of a sync from a book, at
its opening or wake, and at sleep are a white band at the bottom of the screen, over the status bar, drawn by `src/readerhub/Band.cpp`.
In the reader, the band and the question are drawn without a complete refresh, except on a page with a gray image and
for the reader's periodic cleaning. At sleep, whether a sync is due is decided before the sleep screen is drawn: the
screen shows "Synchronisation…", then is drawn again once with the result, the radio off, before deep sleep (log: `sleep
screen drawn again in … ms`). When the pause, "off" or a battery under 20 % skips the sync and something waits to be
sent, the band says so ("En pause · n en attente", "Wi-Fi éteint · …", "Batterie faible · …"), with no second drawing.
No band and no second drawing when no sync is due, nor a second drawing when the held
power button stops the sync and wakes the device; any other key leaves it asleep, with "Interrompue"; a press too
short for the sync's reads of the keys (every 100 ms at best while it joins) does nothing. Only the cover,
dark, light and blank screens have the band.

Sync from a book (design: `docs/superpowers/specs/2026-12-28-sync-open-book-design.md`): in a reader-hub book, the
reader menu, list or toolbar, has "Synchroniser avec reader-hub" (not on the end screen). It queues the page shown,
never a read mark, and runs a manual sync without downloads on the worker while reading goes on: "Synchronisation…" in
the band, then the result, `sync manual (book open, no downloads)` in `sync.log`. The sync goes on when the book is
closed and stops when another book opens. A newer position written by another device in the same file version brings up
a question (`src/readerhub/PositionQuestionActivity.cpp`): "Y aller" goes there, "Rester ici" queues the page shown on
the received revision, a tap outside or Back decides nothing and the next sync asks again. Only input started once the
question is on screen answers it.

Sync at wake (same design): a wake from sleep that reopens a reader-hub book starts, once the page is shown, the same
sync without a manual gesture and without queueing the page (sleep did): `sync wake (book open, no downloads)`, 20 s at
most, Wi-Fi join included, with the same band. Not after a restart, a flash or a crash, not when the opening failed, not
in the `off` position without a connection, not during the pause nor below 20 % of battery. A radio its join switched on
goes off as soon as it ends, unless in `always`, another sync was asked meanwhile or a screen that may use the network
is in front. Any screen counts as one that may, except those `classifyScreen()` lists as `Offline` (the file browser,
the image viewer, some settings screens): they stop a sync and leave the radio to the Wi-Fi manager. In the simulator a
boot is a wake only with `CROSSPOINT_SIM_WAKE_REASON=power` and a card that slept in the book; the pause kept across a
sleep is in RTC memory, which the simulator loses.

Without CrossPoint's own reading position (`progress.bin`: cache cleared, new file version), a reader-hub book opens
on the last position read here, kept in `state.bin`; log `position read here: ...`. If it cannot be mapped to the
file, the book opens at its start, which is neither saved in `progress.bin` nor sent while the reader stays there,
however often it is reopened.

Sync at opening: opening a reader-hub book (list, Home, file browser) starts the same short sync once the page is shown,
`sync open (book open, no downloads)`, under the same conditions, and none when the last sync succeeded, or
a reply was adopted, a minute ago or less (`syncedRecently`). A sync running as the book opens is not counted on: it stops for the book (a list pass, for
memory) and the book's own sync follows. Not at the device's own reopenings (`noteReopen()`: after a restart, a flash or
a crash, the click sleep's repaint).

A received position is adopted only once it is on screen and saved, at an opening as after "Y aller": the reader
shows the page, writes `progress.bin`, then `positionLanded()` makes it the write base. A crash in between keeps the
old base, so the old page cannot replace the newer one.

Server restored from a backup (the rule is reader-hub's spec, under that name): an earlier cycle, a lower revision, or the same one
for another write id, empties the base. A position read here goes back with base 0, so that the server keeps the
furthest, except towards an earlier reading cycle, where it is sent as current, in the server's cycle; a document
only marked unread here, or never read here, takes the server's position. Log: `restored server, revision N after
M, ...`. `state.bin` has been
format 4 since then; 1 to 3 still read, older firmware sets a format 4 file aside. Format 5 adds each document's series
(listed as "Title (Name #2)" and searched); 1 to 4 still read, the series coming with the next sync. A read or
unread mark the restored server refused, because it is back at an earlier cycle, is sent again in that cycle with the
pages read after it, under new ids (the server ignores an id it has seen). Log: `update refused by a restored server`. An unread
the server never took, in a cycle it has reached since (the reply refusing it was lost), is not sent again: that would
erase what another device read in that cycle. This device joins the server's cycle, and sends there a read mark made after the
unread, not the pages queued (they may be older than what was done elsewhere): the next page turned goes. Log: `unread unknown to the server`. Not when the
restored server no longer lists the document (read there, in an unread-only library): its cycle is unknown, and the mark
is lost, without a log. A read mark the server had taken and no longer shows, in our cycle or an earlier one, is sent
again in its cycle (an open book in an earlier cycle waits for the sync with the book closed): within a cycle the server
never takes it back. Accepted: an unread made elsewhere after the restore, which reuses our cycle number, may be undone.
Log: `read mark lost by a restored server`.

Testing with reader-hub's local stack (`~/Projects/github.com/Crocmagnon/reader-hub/dev/stack`, `READER_HUB_REPO`
to use another clone or worktree):

- `mise run e2e-readerhub [group...]`: runs the groups of scenarios below side by side on the simulator, all of them or
  the named ones (`GROUPS` at the end of `dev/e2e_readerhub.py`). Against another reader-hub tree:
  `READER_HUB_REPO=<clone or worktree> mise run e2e-readerhub`. Without mise and Nix, on a Linux host with PlatformIO
  Core, gcc, the SDL2, OpenSSL and curl headers, Go and Docker, and this repository's submodules:
  `E2E_HOST=1 READER_HUB_REPO=<clone> python3 dev/e2e_readerhub.py sim` (builds the simulator itself; what CI runs).
  `E2E_JOBS=<n>` runs at most n groups at once. Each but `no-server` has its own stack, which it starts and stops
  (`STACK_RUN`,
  Crocmagnon/reader-hub#132; a stack already running is neither used nor touched), and its own output,
  `dev/out/e2e/<group>/`: `run.log`, `sim/<scenario>/`. One run at a time per worktree. All the groups:
  about 2 min 30 on 16 cores (simulator already built), against about 14 min one after the other.
  - While working on a PR, the implementer and the reviewers run only the groups the change touches. The full
    `mise run e2e-readerhub` runs once, on the head about to be merged; it runs again only if the code changes after
    that.
  - The scenarios of a group follow each other: they share the book's position and status on the server, and some start
    from the card another left. A new scenario goes in a group that leaves what it needs, or in a new one; keep the
    longest group short, the suite lasts as long as it does.
- What it runs. `no-server` group: the scenarios that need no reader-hub (`dev/e2e_noserver.py`). `journey` group: `readerhub-e2e` (sync, open Three Stories from Livres, three pages, Back queues
  `set_position`, Sync sends it; other groups start with it too, for its card; the script checks `POST /api/v1/sync`
  with the device token, `held` empty and no updates, shows the book `reading`
  at the device's spine and fraction), `readerhub-sleep` (on a copy of that SD with another book's file removed: the
  short sleep sync sends the page just turned, the file stays missing and the last sync time unchanged),
  `readerhub-sleep-cut` (on that SD, through `dev/slow_proxy.py <url> sync 30`, which holds the reply 30 s after the
  server took the request: the sleep sync stops at 20 s, no pause; `readerhub-sleep-resume` then goes back a page and
  the server ends there), `readerhub-sleep-paused` (on that SD, the pause on: no sleep sync), `readerhub-list-progress`
  (on that SD, after another device wrote spine 2, fraction 0.5 through the device API: once synced, the list shows that
  position's percentage, 84 %, not the 33 % this device left), `readerhub-mark-new` (on a copy of that SD with a
  footnote's `links.bin` in the book's cache: mark the book in progress unread from the list, reopen it, Back leaves it;
  the script checks closing queued no position and the server keeps it unread at the start), `readerhub-e2e-read` (on
  `readerhub-mark-new`'s SD: mark it read from the list, the automatic sync that follows sends it; the server no longer
  lists it as not read and BookOrbit says read). `offline` group: `readerhub-ota-refused` (503, 502, 500 from the
  update check), `readerhub-book-status*` (below),
  `readerhub-offline` (on a new `readerhub-e2e` card, `READER_HUB_URL` on a closed port: "Serveur
  injoignable", a held book still opens and turns pages), `readerhub-end-of-book` (the same SD and port: a page turn on the
  end screen of a document opened from the list goes back to it), `readerhub-broken-book` (the same with the books cut
  short: "Impossible d'ouvrir ce livre.", OK goes back to the list), `readerhub-home` (the same SD and port, the Home key's tap set
  to reader-hub: Home to the screen, from a document opened from the list, under its text
  settings, back to it, from one opened from Home to a fresh screen, from the screen Home), `readerhub-wake-sleep` then
  `readerhub-wake` (the same SD and port: sleep on the reader-hub screen in Flux, wake there without a sync, Back then
  sleep from Home leaves no `wake-screen`; `readerhub-wake-back`: Back held at that wake goes Home and removes it),
  `readerhub-nowifi`; the group starts with `readerhub-token` (a wrong token: the status line, then `HTTP 401` in
  `sync.log`), then `readerhub-file-missing`. `position` group: `readerhub-position`,
  `readerhub-position-in` on its card after another device moved the book, `readerhub-finish`. `downloads` group:
  `readerhub-cancel`, `readerhub-sleep-during-sync`, `readerhub-slow-request`, `readerhub-sleep-budget`. `ota` group:
  `ota-uptodate`, `ota-unconfigured`, then `ota-check` on a stack restarted with a dummy release and `readerhub-update`
  (announced after the list's sync, not asked again at the next, asked at once from Settings; the rollback rule is
  host-tested only). `links` group:
  what `mise run e2e-linkmenu` runs. `view` group: `readerhub-view` (over a group "Articles": choose Flux, leave and come back), then
  on its SD `readerhub-view-again` (a restart), `-missing` (Flux's files removed, no server: still Flux, empty),
  `-missing-sync` (the same with the server: Flux downloaded) and `-gone` (the group removed on the server).
  `cache` group: `readerhub-cache-clear` (on a new `readerhub-e2e`
  card, clear the reading cache from the settings, open the book and close it: the server's position is unchanged;
  `readerhub-cache-unplaced`: on a copy of that card without `progress.bin` and with the position in `state.bin` moved
  past the book's end, open and close it twice: nothing is sent until a page is turned).
  `series` group: `readerhub-series` (the script adds a book of
  a series to BookOrbit, listed "Le Phare (Saga #2)"; "saga", "saga 2" and "Saga #2" find it, and an article is found
  by its author and by its site). `browse` group: `readerhub-browse`, `readerhub-open-during-sync`. `triggers` group:
  `readerhub-triggers`. `wifi` group: `readerhub-pause`, `-wifi-off`, `-wifi-popup`, `-always-off`, `-idle-off` (these
  two groups also check `sync.log`). `sleep-band` group: the sleep screen's band (`readerhub-sleep-band`, once per
  screen, then on a cover in grays, whose bottom is checked on the screenshot, and
  without a sync: no band; `readerhub-sleep-key`: a short press during the sync, "Interrompue"; `readerhub-sleep-power`:
  the button held, no second drawing). The `book-*` groups: the sync from an open book (`readerhub-book-*`, below).
- The `readerhub-book-*` scenarios, the only tests of `BookSync::step()`: `-status-sleep` then `-status` (issue 92: a
  book never started, read and put to sleep open, is "En cours" in the list out of network). Then two
  groups, each on a copy of the SD of its own `readerhub-e2e`, each scenario on the SD the one before left, "another
  device" writing through the device API and the server checked after each. `book-sync`: `-sync` and `-sync-list` (both
  menu styles: the page is sent, the book stays open, a
  removed file is not downloaded); `-unsaved` (the other device writes the page shown: with `progress.bin` unwritable
  it is not adopted, once writable it is); through `dev/slow_proxy.py <url> sync 8`, `-turns` (pages turn and the menu opens
  and closes during the sync, the entry chosen again, no question about the page sent), `-close` (the sync ends after
  the book closed) and `-other` (another book stops it; its SD is not passed on). `book-question`: `-go` (the question,
  "Y aller",
  closing queues nothing, a page back is then taken by the server), `-stay` ("Rester ici": the server ends on the page
  here), `-dismiss` (tap outside, then Back: nothing moves, each sync asks again); `-open` (from Home, the last sync two
  minutes old: the opening's sync asks); through the proxy, `-reopen` (closed during its sync and reopened during the
  reader-hub screen's: that one stops, the book's own sync asks) and `-held` (with
  `touchReaderControls` 0, a finger held while the question opens: its release answers nothing); `-end` (no sync entry
  in the end screen's menu). The card scenarios date the card's last sync to now, so that opening the book starts no
  sync of its own, except `-open` and `-reopen`. A tap during the question's refresh is not covered: the simulator refreshes at once. Then
  the sync at wake, `readerhub-book-wake*`, in two groups: `-wake-sleep` makes a card asleep in the book, from which
  every other one of its group starts, woken. `book-wake`: `-wake` (nothing new: no question, the radio off within 4 s),
  `-wake-quiet` (no wake, or position
  `off`: no sync), `-wake-fail` (no network: the pause, no sleep sync), `-wake-browse` (join still failing: Home, the
  file browser, which stops the sync, and back: the radio goes off, no pause) and, through the proxy, `-wake-slow`
  (reply held 20.3 s, past the 20 s budget: pages turn, stopped, no pause). `book-wake-during`: `-wake-always`; through
  the proxy, held 8 s, `-wake-suspend` (sleep during it), `-wake-ask` ("Synchroniser" during it) and `-wake-network`
  (the Wi-Fi networks screen opened during it: the radio stays on); then `-wake-go` and `-wake-stay`, after the other
  device moved the book. Not covered there: the pause across a sleep, the battery under 20 %, and a request cut at the
  budget, as the simulator cannot interrupt one. On the device the client gives up on headers after 15 s
  (`SecureHttpClient.h`): a reply held longer should end `unreachable` about 15 s after the join, with no pause. That
  holds only when the join takes under about 5 s; else the 20 s budget ends the sync first, as `stopped`.
- `mise run e2e-linkmenu`: starts the stack if it is not running (stops it at the end only then), makes a card from
  `dev/sd/` plus a generated `links-test.epub` (its web links point at the stack's articles, whose port is random, so it
  is not kept in `dev/sd/`, where `smoke` wants a single book), and runs two scenarios. `readerhub-link-landscape`, on a
  copy of that card set to landscape (`orientation` 1): a tap on a web link shows the QR code, the URL and the button
  on the 800x480 screen, Back closes it. `readerhub-link-save`: a tap on a web link opens the link screen at once (QR
  code, the URL under it and an "Add to Readeck" button; Back, the header arrow or a tap elsewhere return to the page),
  "Add to Readeck" shows the notice, a second link is queued, a tap on an internal link still jumps; the reader-hub
  screen's sync sends both and the script checks both bookmarks in Readeck. The "save refused" status line is not
  covered: the stack's Readeck accepts any URL.
- `mise run emu-readerhub`: the same journey on the real binary in eink-qemu, from the card `readerhub-e2e` made
  (`dev/emu-steps/readerhub.txt`: open, read, close, resume, the same EPUB outside reader-hub for comparison, mark
  read, sync with heap readings), then `readerhub-sleep.txt` (that card with its last sync aged two hours: Power,
  the sleep sync runs, deep sleep). Output in `dev/out/emu/readerhub*/`; the `[RHUB]` lines give the heap before,
  at its lowest while the manifest is parsed and adopted, and after each sync, and each close's cost.
- `dev/emu-steps/readerhub-large.txt`, by hand: the heap with a large manifest. Seed the stack first, e.g. 400
  Readeck bookmarks with `stack.py readeck add "$ARTICLES_URL/orchard.html?copy=N"`, wait for `stack.py hub count`,
  then `EMU_SD_SEED=dev/sd READER_HUB_URL=http://10.0.2.2:<port> READER_HUB_TOKEN=... python3 dev/emu.py smoke
  dev/emu-steps/readerhub-large.txt`. Stop the stack afterwards (`down.sh`): the other scenarios expect its 7
  documents.

HTTPS in the emulator, with a throwaway CA that only a TEST firmware trusts (`go` from the host, or prefix the
commands with `nix shell nixpkgs#go -c`):

- `go run dev/tlstest.go ca` makes `dev/out/tls/` once: a chain for `10.0.2.2` and `127.0.0.1` shaped as Let's
  Encrypt's RSA one (production's Caddy has `key_type rsa2048`): RSA-4096 root, RSA-2048 intermediate and leaf,
  sha256WithRSAEncryption; and `reader_hub_test_ca.h` with the root.
- `mise run build-tls` builds the TEST firmware to `.pio/build-tls/x4pro/`: `-DREADER_HUB_TEST_CA` makes
  `src/readerhub/certs.h` include that header instead of the ISRG roots. Without the flag, `mise run build` gives the
  same symbols and sizes as main's; only the app header's ELF hash differs.
- `go run dev/tlstest.go proxy <stack url>` serves HTTPS in front of the stack on a free port and prints the guest's
  URL, `https://10.0.2.2:<port>`. Go's `crypto/tls` defaults, as Caddy uses Go's TLS stack: 16 KB records (no
  `max_fragment_length`).
- Then `EMU_BUILD=.pio/build-tls/x4pro EMU_READER_HUB_URL=<that URL> python3 dev/e2e_readerhub.py emu` (the simulator
  part stays on http), or `EMU_BUILD=... READER_HUB_URL=<that URL> ... python3 dev/emu.py smoke <steps>`. Clock: the
  run has `--rtc now`, which the firmware adopts at boot; its SNTP wait before the first TLS request always times
  out in eink-qemu (5 s per HTTPS sync, logged "clock not synced"), so sync times there are not the device's. The
  leaf is valid 90 days from `ca`: after that delete `dev/out/tls/` and rebuild.
- Let's Encrypt's ECDSA chain (signed with ecdsa-with-SHA384) fails with the shipped wolfSSL (`-232`,
  `HASH_TYPE_E`); verifying it needs `-DWOLFSSL_SHA384 -DWOLFSSL_SHA512` (measured: handshake 0.18 to 2.97 s, about
  12 KB less internal heap at the sync's low point).

Known limits, provable only on the device: HTTPS against the production URL (the real Let's Encrypt chain and
ISRG roots), real Wi-Fi (join time, signal), and the sleep sync's battery drain. Check those first on the device,
in that order.

## Device

The X4 Pro is here, and each flash needs Gabriel's agreement. `mise run flash` ran on it on 2026-12-11 (twice, the
NVS and the device secret kept, sync working after); the backup was taken by hand on 2026-12-09 (16 MB,
`Archives/2026-12-09 - X4 Pro sauvegarde flash.bin` in Gabriel's pCloud) and `mise run backup-flash` is checked only for
the "no device" path. Wrapper: `dev/device.py`. It looks for an
Espressif USB Serial/JTAG port (VID 303a, `/dev/ttyACM*`)
before calling pio or esptool; with none it exits non-zero with "no X4 Pro found on USB" and what to check.
`PORT=/dev/ttyACM1 mise run <task>` overrides the detection. On Linux the user may need the `dialout` (or
`uucp`) group.

- `mise run flash`: builds (`pio run -e x4pro`), then writes what `pio run -t upload` would (bootloader at 0x0,
  partitions at 0x8000, `boot_app0.bin` at 0xe000, the app at 0x10000) with esptool `--no-stub`: on the X4 Pro
  esptool's flasher stub stalls after 8 KB, and `pio run -t upload` always loads it. The images and the build
  directory come from `pio project metadata` (so `PLATFORMIO_BUILD_DIR` is followed), the app offset from the built
  `partitions.bin`. NVS (0x9000) is never written: it holds the device secret (`lib/DeviceSecret`), which
  `firmware.factory.bin` written at 0x0 would erase; any image over it is refused. About 75 s for the write. Refuses unless a 16 MB `dev/out/device/flash-*.bin` exists (checked before device detection);
  `SKIP_BACKUP=1` overrides. The device may power off about 25 s after esptool's final reset: press Power.
- `mise run monitor`: serial log (115200) to stdout and `dev/out/device/monitor.log` (appended), reopened
  when the board resets. Opening it does not reset the board (RTS dropped before DTR). Runs until Ctrl-C; set
  `MONITOR_SECONDS=n` to bound it (agents must). The firmware is built with `CROSSPOINT_WAIT_FOR_USB_SERIAL`: a fixed
  250 ms delay at boot, not a wait for a serial client. Pio's monitor
  needs a terminal; `scripts/debugging_monitor.py` needs matplotlib, which the toolchain shell lacks.
- `mise run backup-flash`: full 16 MB flash to `dev/out/device/flash-<YYYYMMDD-HHMMSS>.bin` through pio's esptool,
  `--no-stub` too (about 2.5 min; depends on `build`, which makes pio fetch esptool; checks the size and deletes a
  partial file).

First time with the device:

1. Plug it in, wake it (Power). The default USB personality is Serial/JTAG; File Transfer exports the SD card as
   mass storage and reboots back to Serial/JTAG on exit. Flash and monitor need Serial/JTAG, not USB Drive.
2. `mise run backup-flash` first, before any flash, and keep the file out of the repository (`dev/out/` is
   git-ignored). Check its size is 16777216 bytes.
3. If the device does not show up on a different cable or port, it may be USB-locked (units from third-party
   stores, such as AliExpress; xteink.com units are not). The Xteink Unlocker at
   https://crosspointreader.com/#unlock-tool is needed first. Upstream's warning: only CrossPoint and
   CrossInk are officially supported by that tool; flashing any other firmware on a locked unit may
   permanently brick it or leave it stuck with no recovery path (once re-locked, only OTA is left, and a
   firmware without OTA has no way out). Ask the owner before using the unlocker with this fork.
4. `mise run flash`, then `mise run monitor`. It does not restart the device: to watch a boot, start it first, then
   restart the device (it reopens the port by itself; the very first lines may be missing).

Going back: stock or previous firmware from the backup, in the toolchain shell:
`mise run shell -- .venv/bin/python .cache/platformio/packages/tool-esptoolpy/esptool.py --chip esp32s3
--port /dev/ttyACM0 --no-stub write-flash 0 dev/out/device/flash-<timestamp>.bin` (an example: adjust the port and the file; this rewrites the whole
flash, bootloader and partitions included, and the NVS: the current device secret is lost). To reinstall an official CrossPoint release instead, use the web
flasher at https://crosspointreader.com/#flash-tools.

When a change needs Gabriel's test on the device and the test is about book content, give him a small test EPUB:
check it in the simulator first, copy it to the root of the SD card (when he has connected the card and allows writing), and
tell him how to open it (Home > Browse Files > its name) and what each page must show.

Screenshots and input on the device (touch, keys) need a debug command designed in a later milestone; for
now use the simulator and the emulator for those.

## Releases

`.github/workflows/reader-xteink-release.yml` builds the `x4pro-gh_release` env and publishes a GitHub release with
`reader-xteink-<version>-x4pro.bin` and `SHA256SUMS` (`sha256sum` format). reader-hub serves it to the device (spec:
`docs/superpowers/specs/2026-12-01-ota-via-reader-hub-design.md`).

- Versions are calendar `YYYY.M.N`: `2026.12.1` is the first release of December 2026, `N` counts from 1 within the
  month. The upstream base goes in the notes (`Based on CrossPoint 2.1.0`, the `[crosspoint]` version of
  `platformio.ini`), followed by the titles of the pull requests merged since the previous release, generated by
  GitHub.
- Cutting one, only when Gabriel asks for it: `git fetch --tags origin`, then take the next version from the latest
  published release, the one the workflow compares with: `gh release view -R Crocmagnon/reader-xteink --json tagName
  -q .tagName` (same month: `N+1`; new month: `N = 1`). Then
  `git tag -m "reader-xteink <version>: <summary>" xteink-<version> origin/main && git push origin xteink-<version>`.
  Give `-m`: Gabriel's git config signs tags (`tag.gpgsign`), which makes them annotated, and without a message
  `git tag` opens an editor or fails with "no tag message?". The release notes come from the workflow, not from this
  message. Watch the run of this tag, not an older one: `gh run list -R Crocmagnon/reader-xteink --workflow
  reader-xteink-release.yml --branch xteink-<version> --limit 1 --json databaseId -q '.[0].databaseId'` (empty
  right after the push: wait and run it again), then `gh run watch <id> -R Crocmagnon/reader-xteink --exit-status`.
  The workflow takes the version from the tag, checks it (`dev/release_check.py version`: `YYYY.M.N`, greater than the latest release),
  writes it into `platformio.local.ini`, builds, checks the version is in the image, checks the image fits `app0`
  and carries the `x4pro` board tag (`dev/release_check.py image`), creates a draft release with both files, then
  publishes it. `mise run release-check` runs the checks' tests.
  The tag's commit must be on `origin/main`. The build job has a read-only token; only the release job writes.
- Immutability: immutable releases are on. Once published, a release's assets cannot change and its tag cannot
  move. A failed run leaves at most a draft: delete it (`gh release delete xteink-<version> --yes`) before running
  again, re-runs included (the release job cannot create a release that already exists); if the tag must move too,
  delete it (`git push origin :xteink-<version>`) and tag again.
- Superseding: a bad published release is never fixed in place. Tag the next version, `N+1`.
- Dry run: `gh workflow run reader-xteink-release.yml -R Crocmagnon/reader-xteink -f version=<version>` (a valid one, e.g. `2026.12.1`) builds
  `main` into a **draft** only (no tag is created, nothing is published). Delete the draft afterwards, and always
  before tagging the same version (the tag run cannot create a release that already exists).

## Rollback

A new OTA image boots `PENDING_VERIFY` and must mark itself valid, or the bootloader goes back to the previous
slot at the next boot (design: `docs/superpowers/specs/2026-12-01-ota-via-reader-hub-design.md`, "Rollback").
`src/readerhub/OtaValidity.cpp` overrides the core's weak `extern "C" verifyRollbackLater()` (check:
`nm .pio/build/x4pro/firmware.elf | grep -w verifyRollbackLater` shows one unmangled `T`), so the core no longer
marks it valid at start-up; `loop()` does, once the render task has painted a screen other than the boot splash
(`ActivityManager::firstFrameDone()`), and so does `enterDeepSleep()`, since a wake resets through the bootloader.
Every boot logs the slot label, OTA state and version: `smoke-emu` prints `[OTA] Boot slot app0, state valid, version
2.1.0-dev-…` from an erased
`otadata` (the bootloader writes a VALID entry for the slot it boots), and `state none` means the slot has no entry. A
USB-flashed image is never pending, so `firmware marked valid` only shows on the first boot after an OTA.

- `mise run build-crash-test` builds `.pio/build-crash/x4pro/` with `-DREADER_XTEINK_OTA_CRASH_TEST`: it aborts
  right after the slot line, before any screen. Never USB-flash it (it boot-loops); it is the image to OTA to.
- Rollback needs the bootloader PlatformIO builds (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`), which `mise run
  flash` writes; the X4 Pro's factory bootloader is unknown, and the slot line tells.

eink-qemu (0.9.3) supports it: `eink-qemu flash <build dir>` uses the build's own `bootloader.bin`, the guest's
flash writes (`otadata`) survive its resets within one run, and the bootloader rolls back. Checked by hand: a flash
image from `.pio/build/x4pro` with the crash-test `firmware.bin` written into `app1` (0x650000) and `otadata` set as
an OTA leaves it (entry at 0xe000: seq 1, state 2 VALID; entry at 0xf000: seq 2, state 0 NEW; `esp_ota_select_entry_t`,
CRC `zlib.crc32(seq as <I, 0xFFFFFFFF)`) logs `Boot slot app1, state pending-verify`, aborts, then boots
`Boot slot app0, state valid` and the crash report, with `app1`'s entry now 4 (ABORTED). With the normal
`firmware.bin` in `app1` instead it logs `firmware marked valid` after Home and the entry becomes 2 (VALID). The CLI's
`run` fails at the first guest crash, so the crash case runs `qemu-system-xtensa` directly (the arguments the CLI
prints in its `start` record, with `-display none` instead of its display and QMP sockets); a real OTA (reader-hub's
download) can go through `eink-qemu run` with `--wifi`.

## OTA

Settings, System, Check for updates installs reader-hub's latest firmware for the board
(`src/readerhub/FirmwareUpdater.cpp`; design: `docs/superpowers/specs/2026-12-01-ota-via-reader-hub-design.md`). The
image streams from `GET /api/v1/firmware/<sha256>` (verified TLS, device token, resumed with a Range request after a
cut) straight into the inactive slot; its size and SHA-256 are checked against the offer before `esp_ota_end`, and the
boot slot switches only after that. Any failure aborts the slot write and keeps the running firmware: "Fichier corrompu"
for a hash or size mismatch, "Mémoire insuffisante" below `HttpDownloader`'s TLS floor, "Jeton refusé" for a 401 or 403. At the check as at the download, a 503 says
reader-hub is preparing the update, a 502 that it could not reach GitHub and a 500 that it failed; any other status
or a cut is "Serveur injoignable". The `[RHUB]` lines give the
internal heap before, at its lowest during (sampled at each chunk) and after the install.

- `mise run emu-ota` (`dev/e2e_ota.py`): builds the base image (`OTA_BASE_VERSION`,
  default `2026.1.1`), the offered `2099.1.1` and a crash-test `2099.1.2` as release builds with the test CA (see the
  docstring), then on eink-qemu over `dev/tlstest.go`'s HTTPS, French UI: `ota` (install, the new version boots and
  marks itself valid), `ota-corrupt` (reader-hub's cached blob altered: refused, the base version boots again),
  `ota-cut` (`dev/slow_proxy.py <url> cut` closes the first download at half: the Range resume completes it),
  `ota-norange` (`dev/slow_proxy.py <url> norange`: the same cut, then 200 to the Range request; the install fails and
  the base version boots again),
  `ota-rollback` (the crash-test image boots pending-verify, aborts, and the bootloader goes back to the base slot;
  run with `--no-crash-check` through `EMU_ARGS`). `dev/e2e_ota.py ok cut` runs a subset. It starts its own stack with
  `FIRMWARE_RELEASE_DIR` from `READER_HUB_REPO` and refuses a running one: use a throwaway reader-hub worktree (`git -C
  <reader-hub> wt-add <path> origin/main`), never the stack in use. `OTA_RELEASE_DIR=<dir>` serves that release (a real one, such
  as `2026.12.1`: the steps match any version) instead of building `2099.1.1`, to every case but rollback. Output in `dev/out/emu/ota*/`.
- Recovery when OTA itself is broken: upstream's SD update (Settings, System, SD Card Firmware Update, or hold Down
  while pressing Power for recovery mode) flashes a release's `.bin` from the card; USB flashing (`mise run flash`, or
  the backup, see "Device") stays available.
- On the device: one OTA to a test release and back by SD, the heap of a real TLS download, then the
  rollback with a `build-crash-test` image.

## Merging upstream

On a branch from `main`: `git fetch upstream && git merge upstream/develop`, resolve conflicts, run
`mise run build`, open a PR against `main`. Land it by pushing the merge commit to `main` as a
fast-forward (`git push origin <merge>:main` while `main` is still its first parent), not with the PR's
squash button (the only one the repository allows): a squash drops upstream's history, and the next merge
would replay those commits as conflicts. GitHub then marks the PR merged. This push to `main` is done only on Gabriel's explicit order.

`build_unflags` removes exact strings: if upstream renames `-DFREEINK_CAP_BLE_HID_HOST=1` or
`-DCROSSPOINT_DESSEN_APPS=1`, or gives it another value, the feature silently comes back. After `mise run build`,
this must print 0, and the build log must say `Languages: 2 of`:
`.cache/platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32s3-elf-nm -C .pio/build/x4pro/firmware.elf |
grep -ciE 'nimble|ble_gap|dessen'`.

After the merge, check that no deleted file came back: upstream may add a file at a deleted path without any
conflict. `git ls-files .github/FUNDING.yml .github/ISSUE_TEMPLATE .github/PULL_REQUEST_TEMPLATE.md` must print
nothing; `git rm -f <path>` what it lists (`-f`: in a conflicted merge the file upstream just added is staged,
and plain `git rm` refuses; the content removed is upstream's) (amend the merge commit if it is already created, `git commit --amend`).

Resolving conflicts, by file:

- `README.md`: keep ours (`git checkout --ours README.md && git add README.md`). Then look at upstream's change
  (`git diff <merge-base> upstream/develop -- README.md`) only to see whether it makes a claim of our README wrong.
- `.github/FUNDING.yml`, `.github/ISSUE_TEMPLATE/*`, `.github/PULL_REQUEST_TEMPLATE.md` (modify/delete): keep the
  deletion (`git rm -f <path>`).
- `AGENTS.md` (`CLAUDE.md` is a symlink to it): keep our top block (the quoted lines before `# CrossPoint Reader
  agent guide`) and take upstream's changes below it.
- `platformio.ini`: keep both sides (our `[env:simulator_x4pro]` and `[reader_xteink_slim]` sections are appended at
  the end), and `reader_xteink_slim` in the `extends` of the two `x4pro` envs. `.gitignore`: keep both sides (our
  `/dev/out/` line).
- `.github/workflows/ci.yml`: in the build matrix keep our single `x4pro` entry (a new upstream board is a
  conflict there); keep `main` in the `push` trigger and our `Cache PlatformIO build output` step; on `uses:`
  lines keep our digest-pinned version (Renovate keeps it current); keep our clang-format, ccache and cppcheck cache
  steps (if upstream moves to another clang-format major, change the pinned version); take upstream's version of
  every other hunk.
- Other `.github/workflows/`: upstream's disabled workflows take upstream's version (we do not edit them, so they
  normally do not conflict); `reader-xteink-release.yml` is ours.
- `lib/I18n/translations/*.yaml`: keep both sides (our keys are added), then regenerate the i18n sources with
  `python3 scripts/gen_i18n.py lib/I18n/translations lib/I18n/` (see `.agents/rules/generated-files-cache.md`,
  "Translation workflow"). This only checks that the merged YAML generates: the generated files are git-ignored
  and the build regenerates them, so there is nothing to commit.
- Anything else (fork code in `src/`, `lib/`, `test/` meeting upstream changes): resolve by hand, then build
  (`mise run build`, `mise run sim-build`) and run `mise run smoke-sim` and `mise run smoke-emu`. CI runs the unit
  tests on the PR.
