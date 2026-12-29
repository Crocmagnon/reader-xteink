# Sync banner: implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or
> superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** the sync notices show in a white band at the bottom, in the book, at wake and on the sleep screen, without
flashing the page.

**Architecture:** one drawing function in `src/readerhub/Band`, used by the reader's `BookSync` and by the sleep screen.
The sleep sync is split into a decision, taken before the sleep screen is drawn, and the sync itself; the screen is then
drawn a second time with the result.

**Tech stack:** C++20, the simulator with reader-hub's local stack (`dev/e2e_readerhub.py`).

**Spec:** `docs/superpowers/specs/2026-12-29-sync-banner-design.md`.

## Global constraints

- Band: full width, touching the bottom edge, white, a black line on the page side, one centered line of text cut with
  "…". At least as high as the reader's status bar. In the orientation the renderer has when it is drawn.
- "Synchronisation…" (`STR_RH_SYNCING`) stays as long as the sync runs; a result leaves after
  `ReaderUtils::BOOKMARK_MESSAGE_DURATION_MS`. No new string.
- Sleep band only on `COVER`, `DARK`, `LIGHT` and `BLANK`, and not when Quick Resume replaces them. The other modes sync
  as today, without a band.
- No sync: no band, no second drawing. Stopped by a key: no second drawing if the held power
  button wakes the device, else "Interrompue".
- When a sync starts, its budget and what it sends do not change. `sync.log` and the existing log lines do not change:
  scenarios wait on them.
- The reader's other notices, `freeink-sdk/` and `GUI.drawPopup()` do not change. Upstream files
  (`src/activities/`, `src/main.cpp`): short additions, marked `// reader-hub`.
- CI green: clang-format, cppcheck, x4pro build, `ctest`.

## Working in the repository

- Branch `feat/sync-banner`. Read `docs/reader-xteink/AGENTS.md` and `.agents/rules/coding-standards.md` first.
- `mise run sim-build`, `mise run build` (`-j 4` at most), one heavy job at a time. Format: `./bin/clang-format-fix -g`.
- Local stack: `READER_HUB_REPO=/home/gaugendre/Projects/github.com/Crocmagnon/reader-hub-stack-veille`. The one of
  `reader-hub` belongs to another session: never start, stop or change it.
- `[SIM] SCREEN:` log lines hold the text drawn; `SHOT` in a scenario saves a picture.
- Never flash the device.

## Review focus

- A page turned while the band shows: the new page carries it, with nothing left of the old page (task 1).
- A sync longer than 2.5 s: "Synchronisation…" is still there at 8 s (task 1).
- "Synchroniser" chosen while the wake sync runs: one band, then the manual sync's result (task 1).
- A sync in the position "off", during the pause or below 20 % of battery: no band on the sleep screen (task 2).
- A cover that cannot be read: the default screen carries the band, both times (task 2).

## Task 1: the band in the book

**Files:** create `src/readerhub/Band.{h,cpp}`; modify `src/readerhub/BookSync.{h,cpp}`,
`src/readerhub/PositionQuestionActivity.cpp` (`render()`), `dev/e2e_readerhub.py`, `dev/scenarios/`.

**Produces:**

```cpp
// The band's text and box into the framebuffer, in the current orientation. No refresh.
void drawBand(const GfxRenderer& renderer, const char* text);
```

- [x] **Step 1: failing checks** in `book_wake()`: replace `no_notice()` with `noticed(log, result)`: a `SCREEN:` line
  with "Synchronisation…", and a later one with `result`. `wake`: "Synchronisé à"; `wake-fail`: "Hors ligne"
  (or "En pause", what `outcomeText()` gives). The runs without a wake sync (`wake-quiet`) must show no notice. With
  the reply held 8 s and a page turned at about 6 s (`wake-ask`, or a new scenario): the page after the turn still
  shows "Synchronisation…". Run it: it fails because the wake shows nothing.
- [x] **Step 2:** `drawBand()`. `BookSync::draw()` calls it, then one fast `displayBuffer()` under a
  `ReaderUtils::ReaderRefreshScope`.
- [x] **Step 3:** remove `quiet`: the wake sync says `STR_RH_SYNCING` once `syncOnWake()` returned true (and asks for a
  redraw), then its result. `expire()` leaves the "syncing" notice alone while the sync runs. The question still waits
  for the notice to leave the screen.
- [x] **Step 4:** `PositionQuestionActivity::render()` draws under a `ReaderRefreshScope`.
- [x] **Step 5:** the checks pass. Look at pictures of the band in portrait and landscape, over a page with text down to
  the status bar, and of the question. Compare the page after the notice left with the page before: identical.
- [x] **Step 6:** x4pro build, format, commit.

## Task 2: the band on the sleep screen

**Files:** `src/readerhub/ReaderHooks.{h,cpp}`, `src/readerhub/Band.{h,cpp}`,
`src/activities/boot_sleep/SleepActivity.{h,cpp}`, `src/activities/ActivityManager.{h,cpp}`, `src/main.cpp`,
`dev/e2e_readerhub.py`, `dev/scenarios/`.

**Produces:**

```cpp
// readerhub. Before goToSleep(): the book read at sleep ("" for none), and whether the network may be used (Bluetooth
// stopped).
void noteSleepBook(const std::string& book, bool networkAllowed);
// At the start of the sleep screen, the reader closed and its position queued: decides whether syncOnSleep() will run,
// by today's rules. band: this screen can show it.
void planSleepSync(bool band);
// Runs what was planned. True when a key stopped it.
bool syncOnSleep();
// The band into the framebuffer, for each frame or gray plane of a sleep screen; nothing without a text to show.
void drawSleepBand(const GfxRenderer& renderer);
// The sync ended by itself and its result is not on the sleep screen yet.
bool sleepResultToShow();

// ActivityManager: draws the current sleep screen again; nothing when another activity is in front.
void redrawSleepScreen();
```

- [x] **Step 1: failing checks** on `readerhub-sleep` in the mode `COVER` and in `DARK`: `SCREEN:` shows
  "Synchronisation…" before `sync outcome`, "Synchronisé à" after it, and the second drawing comes before "Entering deep
  sleep". `readerhub-sleep-cut`: "Interrompue". `readerhub-sleep-paused`, and a sync not due: no band, one drawing.
  A key during the sync, if the simulator can press one while asleep: no second drawing; otherwise say it was not
  tried. `CUSTOM`: the sync runs, no band.
- [x] **Step 2:** split `syncOnSleep()`: everything up to the "sleep sync: last sync…" log line goes to
  `planSleepSync()`, in the same order and with the same log lines. Both parts share the plan (configuration, kind, last
  sync time, open book); without a plan, `syncOnSleep()` returns false.
- [x] **Step 3:** the result's words, from the outcome `sync()` returned: one function shared with `bookSyncResult()`.
- [x] **Step 4:** `SleepActivity`: `planSleepSync()` first in `onEnter()`, for every mode. `drawSleepBand()` on the final
  frame only (not on the "Mise en veille" popup nor on the white cleaning pass of an image), after any inversion of the
  frame, so that the band stays white. In a gray image it goes into the base and into both planes: in an absolute
  plane, black and white as in B/W; in an overlay mask, a zeroed rectangle.
- [x] **Step 5:** second drawing in `enterDeepSleep()`, after the Wi-Fi is off and before `display.deepSleep()`, when
  `sleepResultToShow()`. It skips the popup, `refreshVcom()` (9 s on USB) and the plan. Log:
  `sleep screen drawn again in %lu ms: %s`.
- [x] **Step 6:** the checks pass. Look at pictures: gray cover, dark, light, blank, during and after the sync; then a
  wake after it: nothing left of the band.
- [x] **Step 7:** x4pro build, format, commit.

## Task 3: before the merge

- [x] `docs/reader-xteink/AGENTS.md` describes the band and the second drawing ("no notice, only the question" goes);
  the sync design's "No notice" rule points to the new spec; the X4 Pro checkbox of
  `docs/superpowers/plans/2026-12-28-wake-sync-plan.md` is split into what was tried and what was not.
- [x] `ctest`, the whole `mise run e2e-readerhub`, x4pro build from an empty cache.
- [x] Final review of the whole branch, CI green.
- [x] On the X4 Pro, with Gabriel's agreement for the flash: the four tries of the spec, "What shows it works"
  (2026-12-29, 161d132f; the short press was not seen, accepted in the spec; the position
  question was not reported as tried).

## Later

- The band drawn as part of the page: during a sync, a page turn costs one more fast refresh (about 0.5 s).
- An automatic check that the band does not flash. The emulator's log shows it (`8279x4_gray_pre_DRF` on an antialiased
  page, instead of `8279x4_DRF`), but its scenario needs a card made by hand; judged on the device for now.
