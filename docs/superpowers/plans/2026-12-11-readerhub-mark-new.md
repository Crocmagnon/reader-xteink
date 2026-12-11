# reader-hub mark-new Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** An in-progress reader-hub document can be marked unread from the list, and stays unread when reopened.

**Architecture:** The long-press options gain "Mark as unread" for a reading row. Marking unread also removes the
book's CrossPoint `progress.bin`, through a new reader hook, so the reader reopens it as never opened.

**Tech Stack:** C++ firmware (CrossPoint), simulator scenarios, `dev/e2e_readerhub.py` against reader-hub's stack.

**Spec:** `docs/superpowers/specs/2026-12-11-readerhub-mark-new-design.md`

## Global Constraints

- Label: the existing `STR_RH_MARK_UNREAD` ("Mark as unread" / « Marquer comme non lu »); no new string.
- Fork rule: reader-hub code stays in `src/readerhub/` and `dev/`; no change to `src/util/BookProgress.*`.
- One transient heap allocation (the `Epub` object, for its cache path), as `loadBookProgress` does.

## Review Focus

- The row's status changes while the options are shown (a sync adopts "read"): the choice still acts on the status
  captured at long-press, as today; `queueMarkUnread` ignores a document already unread.
- A held file missing from the card (`held` without the id): no removal, no crash.
- `progress.bin` absent (never opened here): removal fails quietly, nothing logged as an error.
- Reopening after the removal: the first opening lands on the text reference and closing queues nothing.

---

### Task 1: Reproducer scenario, red on main

**Files:**
- Create: `dev/scenarios/readerhub-mark-new.txt`
- Modify: `dev/e2e_readerhub.py` (`e2e()`), `docs/reader-xteink/AGENTS.md` (e2e scenario list)

- [ ] **Step 1:** Scenario on part 1's SD (`SIM_SD_SEED=dev/out/sim/readerhub-e2e/sd`, English): Home, reader-hub,
  Livres, long-press "Three Stories" (`ENTER:1500`), `WAIT:SCREEN: .*Mark as unread`, `DOWN DOWN ENTER`,
  `WAIT:marked \S+ unread, 1 queued, state saved`, `WAIT:sync outcome: ok`, open the book (`ENTER`),
  `WAIT:Entering activity: EpubReader`, a few seconds, `BACK`, `WAIT:Entering activity: ReaderHub`,
  `WAIT:sync outcome: ok`, `QUIT`.
- [ ] **Step 2:** In `e2e()`, after part 1's checks: run it; assert the log has no `closed: spine` line after
  `Entering activity: EpubReader`; `wait_for` the server's `Three Stories` status `unread` with position spine 0,
  fraction 0. Seed `readerhub-e2e-read` from `dev/out/sim/readerhub-mark-new/sd` (its device state knows the new
  cycle; from part 1's SD its mark_read would be a stale cycle).
- [ ] **Step 3:** `mise run e2e-readerhub` on main: fails at `WAIT:SCREEN: .*Mark as unread` (the options of a
  reading row are Open and Mark as read).

### Task 2: Options and progress removal

**Files:**
- Modify: `src/readerhub/ReaderHubActivity.cpp` (`onRowLongPress`, `setRead`), `src/readerhub/ReaderHooks.h/.cpp`

**Interfaces:**
- Produces: `void readerhub::forgetReadingPosition(const std::string& path)` in `ReaderHooks.h`: removes
  `<Epub(path, "/.crosspoint").getCachePath()>/progress.bin`; logs `RHUB` info `reading position forgotten: <path>`
  when a file was removed.

- [ ] **Step 1:** `onRowLongPress`: options built from the status: Reading → Open, Mark as read, Mark as unread;
  Read → Open, Mark as unread; Unread → Open, Mark as read. The callback maps the choice index to the action.
- [ ] **Step 2:** `setRead(id, false)`: after the state is saved and outside both locks, `forgetReadingPosition` on
  the held file's path (resolved under the hub lock with the queueing).
- [ ] **Step 3:** Prove the removal is needed: with step 2 left out, `mise run e2e-readerhub` fails on the
  `closed: spine` assertion (the book reopens at the old page). Then with it: green in full.
- [ ] **Step 4:** `pio run -e x4pro`, clang-format 21 on the touched files, commit, push, draft PR.
