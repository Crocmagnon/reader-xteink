# Sync at wake: implementation plan (PR 3 of the open-book sync)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or
> superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** waking in a reader-hub book starts, once the page is shown, a short background sync that proposes a newer
position from another device, without a gesture.

**Architecture:** a third trigger for the sync tied to the open book (PR 2), with a 20 s ceiling. `main.cpp` notes the
wake, the reader's `BookSync` starts the sync at the first page and stays silent about its result. The Wi-Fi policy
learns to switch off at once a radio that this sync switched on.

**Tech stack:** C++20, GoogleTest (`test/reader_hub`), the simulator with reader-hub's local stack, eink-qemu.

**Spec:** `docs/superpowers/specs/2026-12-28-sync-open-book-design.md`, "PR 3", "Traces", "What shows it works".

## Global constraints

- 20 s at most, Wi-Fi join included; no download; `SyncTrigger::Wake`, an automatic sync.
- Position "off" without a connection, pause, or battery below 20 %: nothing started, nothing recorded in the state or
  in `sync.log`. One serial log line says why.
- Only a wake from sleep that reopens a reader-hub EPUB: not a restart, a flash or a crash, nor a wake on Home or on the
  reader-hub screen.
- No notice, neither at the start nor at the end. Only PR 2's question shows. Reading never waits.
- The page never moves without « Y aller ».
- The radio goes off as soon as this sync ends if its join switched it on, except: position "always", another sync asked
  meanwhile, a screen that needs the network in front.
- Upstream files (`src/activities/`, `src/main.cpp`): calls only, marked `// reader-hub`. State format unchanged.
  No new string.
- CI green: clang-format, cppcheck, x4pro build, `ctest`.

## Working in the repository

- Branch `feat/wake-sync`, from an up-to-date `origin/main` that has PR #95. Read `docs/reader-xteink/AGENTS.md` first.
- Host tests: `cmake -S test -B build/test`, `cmake --build build/test`, `ctest --test-dir build/test`.
- Format: `./bin/clang-format-fix -g`. x4pro build with `-j 4` at most; one heavy job at a time.
- Local stack: `READER_HUB_REPO=/home/gaugendre/Projects/github.com/Crocmagnon/reader-hub-stack-veille`. The one of
  `reader-hub` belongs to another session.
- Existing scenarios wait on existing log lines: what is added goes at the end of a line.
- The simulator boots as a wake only with `CROSSPOINT_SIM_WAKE_REASON=power` and a card that slept; without it, the same
  card boots as after a restart.

## Review focus

- Position "always": the wake sync is decided once the boot join has ended, never during it (task 2).
- « Synchroniser » chosen while the wake sync waits or runs: the manual sync runs, its notices show, and the radio
  follows the idle rule (tasks 1 and 2).
- The KOReader sync, or another network screen, opened during the sync: the radio stays on for it (task 1).
- The book fails to open at the wake, then another book is opened by hand: no wake sync (task 2).
- The device goes back to sleep during the sync: it stops, and the sleep sync follows its own rules (task 3).

## Task 1: the radio goes off with the sync that switched it on

**Files:** `lib/ReaderHub/WifiPolicy.{h,cpp}`, `test/reader_hub/WifiPolicyTest.cpp`, `src/readerhub/WifiManager.{h,cpp}`.

**Produces:**

```cpp
// WifiPolicy. The use that just ended was the only reason for the radio: tick() switches it off without the idle
// delay. Nothing in "always" or while a use runs; forgotten at the next use, at a change of position, and once a
// screen that owns the radio is in front.
void offAfterUse();
bool offAfterUsePending() const;

// readerhub::wifi. The wake sync's last word, after release(): offAfterUse() when its own acquire() switched the radio
// on, connected or not. Any task.
void wakeSyncEnded();
```

`acquire()` records whether it switched the radio on (`beginJoin()`'s result; false when already connected).
`tick()`'s switch-off for it is logged as `wifi off: wake`; "setting" and "usb" keep their reasons. `wakeSyncEnded()`
sets `checkNow`.

- [x] **Step 1: failing tests** in `WifiPolicyTest.cpp`, the radio switched on by the manager, `useStarted(0)` then
  `useEnded(1000)` then `offAfterUse()`:
  - `OffAfterUseSkipsTheIdleDelay`: `tick(1001, r, Screen::Reading, true)` is `SwitchOff` for `Connected` and for `On`;
    `offAfterUsePending()` is false after it.
  - `OffAfterUseOnlyForOurRadio`: with `switchedOnByManager` false, `None`.
  - `OffAfterUseNotInAlways`: `None`, never pending.
  - `OffAfterUseForgottenByAnotherUse`: `useStarted(1001)`, `useEnded(1002)`: `tick(1003, …)` is `None`; the idle rule
    applies at `1002 + 180000`. Called during a use: not pending.
  - `OffAfterUseForgottenOnABusyScreen`: `tick(…, Screen::Busy, true)` is `None`, then `tick(…, Screen::Reading, true)`
    is `None` too.
  - `OffAfterUseForgottenByAModeChange`: `setMode(WifiMode::Always, Radio::Connected)`: not pending.
- [x] **Step 2:** run them, they fail to compile or fail; implement in the policy; they pass.
- [x] **Step 3:** `wakeSyncEnded()` in the manager; x4pro build; commit.

## Task 2: the trigger

**Files:** `lib/ReaderHub/SyncLog.{h,cpp}`, `test/reader_hub/SyncLogTest.cpp`, `src/readerhub/SyncRunner.h`,
`SyncWorker.{h,cpp}`, `ReaderHooks.{h,cpp}`, `BookSync.{h,cpp}`, `WifiManager.cpp`; calls in `src/main.cpp` and
`src/activities/reader/EpubReaderActivity.cpp`.

**Consumes:** `wifi::wakeSyncEnded()` (task 1).

**Produces:**

```cpp
enum class SyncTrigger { Manual, Auto, Sleep, Wake };  // "wake" in sync.log
// SyncRunner.h, replaces SHORT_SLEEP_BUDGET_MS: a sync nobody waits for with the device awake for it.
constexpr unsigned long SHORT_SYNC_BUDGET_MS = 20000;

// worker. trigger: Manual or Wake.
void requestForBook(SyncTrigger trigger = SyncTrigger::Manual);

// ReaderHooks. setup(), a wake from sleep that reopens this book; kept only for a reader-hub file.
void noteWake(const std::string& path);
// True once, for the book noted; the note is gone whatever the book.
bool takeWake(const std::string& path);
// Starts the wake sync of the open book, unless the network is not allowed or the battery is low (logged).
// The worker must be idle: the position "always" joins at boot, and the radio is read here.
bool syncOnWake();

// BookSync. The reader has opened this book.
void opened(const std::string& path);
```

- [x] **Step 1: failing test** in `SyncLogTest`: `syncLogStart(…, SyncTrigger::Wake, "book open, no downloads")` is
  `2026-12-02 19:03:48 sync wake (book open, no downloads)`; `syncLogEnd(…, SyncTrigger::Wake, "ok", 3, true)` is
  `2026-12-02 19:03:48 sync wake: ok after 3 s, Wi-Fi asked`. Then the enum and its name.
- [x] **Step 2: the worker.** A `Wake` pass gets `.deadline = millis() + SHORT_SYNC_BUDGET_MS`, taken when the pass
  starts. When the task ends (no further pass) and its last pass ran as `Wake`, it calls `wifi::wakeSyncEnded()`, after
  the critical section that clears `taskRunning`. Merging is unchanged: a manual request wins.
- [x] **Step 3: the hooks.** `syncOnWake()`: `wifi::allowAutomaticJoin()`, then the battery check of `syncOnSleep()`,
  shared rather than copied, then `requestForBook(SyncTrigger::Wake)`. Log lines: `wake sync skipped: network not
  allowed`, `wake sync skipped: battery N%`. `allowAutomaticJoin()`'s own line becomes `automatic join not allowed: …`
  (no scenario waits for it).
- [x] **Step 4: `BookSync`.** `opened()` keeps `takeWake(path)`. In `step()`, once the page shown is the one drawn:
  - « Synchroniser » chosen: as today, and the pending wake sync is forgotten;
  - else a pending wake sync: wait while `worker::running()`, then `syncOnWake()`, once, whatever it answers. The page
    is not queued: it was at sleep;
  - its end: the received position is handled as for a manual sync (question, or silent adoption on the page shown), but
    no notice, `tellResult()` included. A manual sync asked meanwhile brings the notices back.
  `due()` covers the pending wake sync.
- [x] **Step 5: the calls.** `main.cpp`, in the branch of `setup()` that reopens the book after a sleep:
  `noteWake(path)` only when `resume == BootResume::SplashlessWake`. `EpubReaderActivity::loadBook()`:
  `bookSync.opened(bookPath)` at the start of `loadBook()`, so that a failed opening drops the note.
- [x] **Step 6:** host tests, x4pro and simulator builds; commit.

## Task 3: end-to-end scenarios

**Files:** `dev/scenarios/readerhub-book-wake*.txt`, `dev/e2e_readerhub.py`, `docs/reader-xteink/AGENTS.md`.

A new `book_wake(env, card)` in `book()`, before `book_end()`. Each run starts from a card that slept in the book, with
`CROSSPOINT_SIM_WAKE_REASON=power`, and ends asleep in it when the next one needs that. `Card.run()` takes extra
environment for this.

- [x] Another device moves the book, wake, « Y aller »: the page is there, `sync.log` has
  `sync wake (book open, no downloads)` then `sync wake: ok`, and no `Synchronisation` notice shows. `wifi off: wake`
  comes within 4 s of the end of the sync (the manager's check is every 3 s).
- [x] The same with « Rester ici », then sleep: the server ends on the page here.
- [x] Nothing new on the server: no question, no notice.
- [x] The same card without `CROSSPOINT_SIM_WAKE_REASON`: no `sync wake`.
- [x] Settings `{"wifi": "off"}`: `wake sync skipped: network not allowed`, no `sync wake` in `sync.log`, no
  `wifi on`.
- [x] `CROSSPOINT_SIM_WIFI_CONNECT=fail`: `sync wake: offline`, then `automatic syncs paused: no network`; the sleep that
  follows skips its sync.
- [x] Through `dev/slow_proxy.py`, the reply held 20.3 s: pages turn meanwhile; `sync wake: stopped after` 19 to 21 s; no
  pause.
- [x] Reply held 8 s: sleep during the sync: it stops, then the device sleeps; and « Synchroniser » chosen during it: a
  `sync manual` follows, its notice shows, no `wifi off: wake`.
- [x] Reply held 8 s, a network screen opened from the reader during the sync: no `wifi off: wake`.
- [x] Settings `{"wifi": "always"}`: `wifi on: boot`, then `sync wake: ok`, no `wifi off`.
- [x] The whole `mise run e2e-readerhub` and `mise run emu-readerhub` pass; `AGENTS.md` describes the wake sync and the
  scenarios; commit.

The pause kept across a sleep is in RTC memory, which the simulator loses: the wake during a pause is tried on the
X4 Pro, and its rule is `NoNetworkPausesAutomatic`.

## Task 4: before the merge

- [x] eink-qemu, HTTPS test build, a wake in the 53 KB chapter with pages turned during the sync, three runs: DRAM low
  point and failures added to `benchmarks.md`. A failed sync or layout: stop, the main session reports to Gabriel.
- [x] Final review of the whole branch, CI green (on 3182e2b6; the later commits, monitor and docs only, reviewed apart).
- [x] On the X4 Pro, with Gabriel's agreement for the flash: read on the Kobo, wake in the same book and answer; pages
  turned during the sync; wake twice out of Wi-Fi range, the second tries nothing; back to sleep right after a wake;
  `sync.log` durations against the 20 s.
- [ ] Not tried on the X4 Pro: the file browser opened while the wake sync joins (issue #98), no wake sync below 20 % of
  battery, how long the sleep screen waits after a wake cut short (seen as "very fast", not timed).

### Result on the X4 Pro (2026-12-29, 3182e2b6, on battery, from `sync.log` and Gabriel)

The first tries that morning, with the serial monitor open, do not count: opening the port restarted the device, and a
restart is not a wake (fixed in `dev/device.py`).

- Read on the Kobo, then wake in the same book: `sync wake: ok after 9 s`, `wifi off: wake`; the question came up by
  itself and Gabriel answered it (which answer is not known, nothing looked wrong).
- Wake without Wi-Fi: `automatic syncs paused: no network`, `sync wake: offline after 11 s`, `wifi off: wake`. Second
  wake: nothing in `sync.log`, as expected.
- "Synchroniser" just after the box's Wi-Fi was switched back on: the pause is lifted, `sync manual: offline after
  11 s`; the network was probably not up yet. 43 minutes later: `sync manual: ok after 10 s`.
- Pages turned during a wake sync: nothing wrong seen, `sync wake: ok after 12 s`, `wifi off: wake`.
- Back to sleep as soon as the text shows: `sync wake: stopped after 0 s`, the sleep screen comes "very fast"
  (Gabriel, not timed). The sleep sync that follows was cut by the next wake (`stopped after 6 s`).
- CrossPoint's home, then the reader-hub screen, as soon as the text shows: the wake sync goes on (`ok after 13 s`),
  then `sync auto: ok after 8 s`. No `wifi off: wake`, as another sync was asked meanwhile.
- Every wake sync ends under the 20 s.

Not tried on the device: the file browser opened during the join (covered in the simulator by
`readerhub-book-wake-browse`), the 20 % battery rule. An earlier try left no `sync wake` line, only a `sync auto`: the
book was probably left before its text showed; not proven.
