# Sleep sync sends the position: implementation plan (PR 1 of the open-book sync)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or
> superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** a sleep sends the reading position (or read/unread mark) waiting in the queue, in 20 s at most.

**Architecture:** the rule that says when the sleep sync is due (`lib/ReaderHub/Persistence`, pure) gains a third
answer, a short sync, chosen when only the queue makes it due. `sync()` gains an option to skip downloads, and one
place decides what an adopted reply records, so that a short sync does not postpone the next full one. The queue's
"sent" marks are saved before the request, so that a sync cut short cannot make the server drop the next position.

**Tech stack:** C++20, GoogleTest (`test/reader_hub`), the simulator with reader-hub's local stack.

**Spec:** `docs/superpowers/specs/2026-12-28-sync-open-book-design.md`, "PR 1" and "Traces".

PR 2 (manual sync and the question) gets its own plan once this PR is merged.

## Global constraints

- Short sync: 20 s ceiling, Wi-Fi join included, no download. Full sync: today's rules and 60 s, unchanged.
- An update in `ReaderHubClient::queue` makes it due, wherever the device sleeps from. Links to save (`saves`) do not.
- No change to the state file format (`STATE_FORMAT_VERSION` stays 3), nor to upstream files.
- No new heap allocation beyond log strings.
- CI green: clang-format, cppcheck, x4pro build, `ctest`.

## Working in the repository

- Branch `feat/sleep-sync-position`, from an up-to-date `origin/main`. Read `docs/reader-xteink/AGENTS.md` first.
- Once per worktree: `git submodule update --init --recursive` (the host tests need the SDK).
- Host tests: `cmake -S test -B build/test`, `cmake --build build/test`, `ctest --test-dir build/test`.
- Format: `./bin/clang-format-fix -g`. Firmware: the x4pro build with `-j 4` at most, one heavy job at a time.
- Existing scenarios wait for lines starting with `sleep sync: last sync`: what is added goes at the end of the line.

## Review focus

- Files missing and a short sync at every sleep: the full sync still comes at its hour (task 1, `RecordAdoption`).
- A failure shown on the status line ("Hors ligne") goes away after a short sync succeeds (task 1, `RecordAdoption`).
- A sync stopped half-way through its downloads, then a short one: the files are still due at once (task 1).
- During the pause, a queued position starts no sync (task 2, scenario). That the pause survives a sleep is checked on
  the X4 Pro: the simulator loses RTC memory at each wake.
- The 20 s spent after the server took the position, then a page further back: the server ends on it (task 3).
- A key pressed during the join: stopped, no pause (task 1, `JoinEnded`).

## Task 1: the rules

**Files:** `lib/ReaderHub/Persistence.{h,cpp}`, `lib/ReaderHub/SyncLog.{h,cpp}`; tests in
`test/reader_hub/ReaderHubTest.cpp` and `SyncLogTest.cpp`.

**Produces:**

```cpp
// Why a sleep sync is due. Age (last sync old, unknown, or clock not trusted) and Files are full syncs; Queue is short.
enum class SleepSync { None, Queue, Files, Age };
// Replaces sleepSyncDue(): Age, else Files, by its rules; else Queue when queued > 0; else None.
SleepSync sleepSyncKind(const SyncStatus& status, int64_t now, size_t pendingDownloads, size_t queued);
const char* sleepSyncReason(SleepSync kind);  // "queue, no downloads", "files", "age"; "" for None

// What an adopted reply records. missing: the files the reply asks to download.
void recordAdoption(SyncStatus& status, int64_t now, bool downloads, size_t missing);

// How a join that did not connect ended: Stopped when a stop was asked, else Offline, the deadline included.
SyncOutcome joinEnded(bool stopAsked);

// detail, when not empty, goes in brackets: "... sync sleep (queue, no downloads)". syncLogEnd() does not change.
std::string syncLogStart(const struct tm& local, SyncTrigger trigger, std::string_view detail = {});
```

`recordAdoption`:

| case | lastSyncTime, outcome | lastAttemptTime | lastAttemptOutcome |
|---|---|---|---|
| nothing missing | now, "ok" | now | "ok" |
| missing, downloads on | now, "ok" | now | `ATTEMPT_STOPPED` (as today) |
| missing, downloads off | unchanged | now | "ok", but `ATTEMPT_STOPPED` stays |

- [ ] **Step 1: tests.** Turn the `sleepSyncDue` tests into `sleepSyncKind(..., 0)` ones (`true` → `Age` or `Files`
  according to the case, `false` → `None`), and add, with `last = 1'800'000'000`:

```cpp
TEST(SleepSync, AQueuedUpdateMakesAShortOneDue) {
  const SyncStatus synced{last, "ok"};
  EXPECT_EQ(sleepSyncKind(synced, last + 60, 0, 1), SleepSync::Queue);
  EXPECT_EQ(sleepSyncKind(synced, last + 60, 2, 1), SleepSync::Queue);  // files wait for their 10 minutes
  EXPECT_EQ(sleepSyncKind(synced, last + SLEEP_RETRY_S, 2, 1), SleepSync::Files);
  EXPECT_EQ(sleepSyncKind(synced, last + SLEEP_SYNC_INTERVAL_S, 0, 1), SleepSync::Age);
  EXPECT_EQ(sleepSyncKind({last, SLEEP_DOWNLOADS_LEFT}, last + SLEEP_RETRY_S, 2, 1), SleepSync::Queue);
}
```

  `RecordAdoption`: one test per row of the table, plus: from `{last, "ok", last, "offline"}`, a reply adopted at
  `last + 60` with files missing and no downloads leaves `lastAttemptOutcome` at "ok", and `sleepSyncKind(status,
  last + SLEEP_RETRY_S, 2, 0)` is `Files` (it would be `None` if `lastSyncTime` had moved).
  `JoinEnded`: `true` → `Stopped`, `false` → `Offline`. Sync log: "2026-12-02 19:03:48 sync sleep (queue, no
  downloads)"; the lines without detail are unchanged.
- [ ] **Step 2:** build and run the host tests; they fail to compile on the missing names.
- [ ] **Step 3:** implement; update the comments of `SyncStatus` and of the sleep rule. `sleepSyncDue` is removed.
- [ ] **Step 4:** adapt the callers with no change of behaviour: `syncOnSleep` passes `queued = 0`, `exchange()` records
  through `recordAdoption` with `downloads = true`. Task 2 brings the real values.
- [ ] **Step 5:** host tests and x4pro build pass; commit.

## Task 2: the short sleep sync

**Files:** `src/readerhub/SyncRunner.{h,cpp}`, `src/readerhub/ReaderHooks.{h,cpp}`; new
`dev/scenarios/readerhub-sleep-paused.txt`; `dev/scenarios/readerhub-sleep.txt` (comment); `dev/e2e_readerhub.py`;
`docs/reader-xteink/AGENTS.md`.

**Consumes:** task 1's functions. **Produces:** `SyncOptions::downloads` (`bool`, default `true`), which PR 2 reuses,
and `SyncOptions::detail` (for `syncLogStart`).

- [ ] **Step 1: scenarios, failing.** In `dev/e2e_readerhub.py`, a `sleep_short(env, seed)` called from `e2e()` right
  after `seed` is defined and before `list_progress`: later, another device has moved the book, or its cycle changed.
  - Short: `readerhub-sleep.txt` as it is, on a copy of `readerhub-e2e`'s SD with one held EPUB other than the book
    removed. Checks: the server's position is the one logged at closing; `sync.log` has "sync sleep (queue, no
    downloads)" then "sync sleep: ok"; the removed EPUB is still missing; `lastSyncTime` in `state.bin` has not changed
    (layout in `dev/readerhub_age.py`).
  - Paused: `readerhub-sleep-paused.txt`, with `CROSSPOINT_SIM_WIFI_CONNECT=fail`, in one run: enter the reader-hub
    screen (its automatic sync fails and pauses), Back, open the book, turn a page, `SLEEP`. Waits for "closed: ... 1
    queued" then "sleep sync skipped: network not allowed"; `sync.log` has no "sync sleep".
  - Run them: the first fails with "sleep sync not due"; the second passes already, it guards the pause.
- [ ] **Step 2: `sync()`.** With `downloads` false, `exchange()` adopts the reply and deletes as today, then downloads
  nothing. It records through `recordAdoption`. At the end of `sync()`, an `Ok` without downloads writes nothing more
  (it would erase a kept `ATTEMPT_STOPPED`). Update the comments of `SyncRunner.h` on what the state records.
- [ ] **Step 3: the deadline during the join.** `sync()` tells a stop asked (`options.stop()`) from an expired deadline;
  the stop asked is remembered on its own, since the check may consume a key press, and it wins over the deadline. A
  join that did not connect ends as `joinEnded(stopAsked)`. An `Offline` from an expired deadline must survive the "once
  stopped, nothing more is saved" step below it, so the attempt is recorded and the pause set.
- [ ] **Step 4: `syncOnSleep`.** Use `sleepSyncKind`, `client.queue.size()`, and `SHORT_SLEEP_BUDGET_MS = 20000` next to
  `SLEEP_BUDGET_MS`. The "files left" step after the sync stays for a full one only. The "sleep sync: last sync ..." log
  line ends with the reason (`, due: <sleepSyncReason>`), which is also the `detail` of `sync.log`. Update the comment
  in `ReaderHooks.h`.
- [ ] **Step 5:** scenarios pass, then the whole `mise run e2e-readerhub` and `mise run emu-readerhub`. Check the
  deadline rule once with a temporary 5 s budget and `CROSSPOINT_SIM_WIFI_CONNECT=fail` (a join waits 10 s): outcome
  "offline", then the pause. Not committed.
- [ ] **Step 6:** `docs/reader-xteink/AGENTS.md`: the short sleep sync in "Wi-Fi and syncs", the new scenario, and
  `readerhub-sleep`, which with a page turned no longer logs "not due".
- [ ] **Step 7:** x4pro build, `ctest`, clang-format, cppcheck; commit.

## Task 3: a sync cut short after the server took the position

Today `buildRequest` marks the updates sent in memory only, and a stopped sync saves nothing. After the restart that
ends a sleep, the next position replaces the update the server already has, with its old base: the server ignores it,
and the book later jumps to the older, further page. Short syncs at each sleep would make this common.

**Files:** `src/readerhub/SyncRunner.{h,cpp}`, `dev/slow_proxy.py`, `dev/e2e_readerhub.py`,
`docs/reader-xteink/AGENTS.md`.

- [ ] **Step 1: reproducer, failing.** `dev/slow_proxy.py <url> sync [seconds]` (default 15, as today). In
  `sleep_short`, on another copy of the SD: `readerhub-sleep.txt` through the proxy holding the reply 30 s (raise
  `CROSSPOINT_SIM_WAIT_TIMEOUT_MS`): the server has the new position, the outcome is "stopped", with no pause and the
  position still queued. Then, on that SD, `readerhub-sleep-resume.txt` straight to the server: it goes back a page, and
  the server must end on the position logged at that closing. It must fail there, on the server's further position. If a
  page back closes on the position the server had before, turn more pages first, so that the three positions differ.
- [ ] **Step 2: the fix.** In `exchange()`, right after `buildRequest`, `lock.save()` when `sentIds` is not empty. A
  failed save is logged and the sync goes on. The file format already holds the mark. Update the comments that say a
  stop before the adoption changes nothing.
- [ ] **Step 3:** the reproducer passes, then the whole `mise run e2e-readerhub`; x4pro build, `ctest`, clang-format,
  cppcheck; document the proxy's option; commit.

## Before the merge

- [ ] Independent review of the PR's head, CI green.
- [ ] Gabriel's test on the X4 Pro (label `à tester`; the flash needs his agreement):
  - read a few pages within an hour of a sync, sleep: the Kobo, once synced, opens on that page;
  - out of Wi-Fi range, read and sleep twice: `sync.log` shows one attempt and the pause, and none for the second sleep;
  - the durations in `sync.log`, against the 20 s.
