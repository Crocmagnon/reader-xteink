# Manual sync from a book, and the question: implementation plan (PR 2 of the open-book sync)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or
> superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** « Synchroniser » in the reader menu sends the current page while reading goes on, and a newer position from
another device is proposed, never applied unasked.

**Architecture:** the sync worker learns a second kind of pass, tied to the open book: it protects that book, downloads
nothing and is not stopped by the reader. `applyReply` reports a candidate position for the protected book, kept in
memory. The reader shows it in a small dialog activity; a position is adopted as the write base only once its page is
shown and saved, at opening too.

**Tech stack:** C++20, GoogleTest (`test/reader_hub`), the simulator with reader-hub's local stack, eink-qemu.

**Spec:** `docs/superpowers/specs/2026-12-28-sync-open-book-design.md`, "PR 2", "Traces", "What shows it works".

## Global constraints

- The sync from a book downloads nothing (`SyncOptions::downloads = false`), is `SyncTrigger::Manual`, has no ceiling.
- State file format unchanged (`STATE_FORMAT_VERSION` stays 3). The candidate is never saved.
- `HubLock` is never held while laying out a page; the render lock is never taken under it.
- The page never moves without « Y aller ». Opening a book from a list still applies a position without asking.
- Upstream files (`src/activities/`, `src/main.cpp`): calls only, marked `// reader-hub`; the logic goes in
  `src/readerhub/`. EPUB only.
- New strings in `english.yaml` and `french.yaml` only.
- CI green: clang-format, cppcheck, x4pro build, `ctest`.

## Working in the repository

- Branch `feat/manual-sync-question`, from an up-to-date `origin/main`. Read `docs/reader-xteink/AGENTS.md` first.
- Host tests: `cmake -S test -B build/test`, `cmake --build build/test`, `ctest --test-dir build/test`.
- Format: `./bin/clang-format-fix -g`. x4pro build with `-j 4` at most; one heavy job at a time.
- Local stack: `READER_HUB_REPO=/home/gaugendre/Projects/github.com/Crocmagnon/reader-hub-stack-veille`. The one of
  `reader-hub` belongs to another session.
- Existing scenarios wait on existing log lines: what is added goes at the end of a line.

## Review focus

- A page turned during the sync: the page sent just before is not taken for another device's (task 2).
- The layout fails, or the device stops, after « Y aller » or at opening: the old base stays (tasks 2 and 3).
- Another book, an XTC one included, opened during the sync: it stops; the same book reopened: it goes on (task 4).
- The answer comes after the state moved on (a sync adopted a newer position): nothing changes (task 2).
- « Rester ici » behind the received position, with a position already queued: the server ends here (tasks 2 and 6).

## Task 1: memory, before anything is built

**Files:** `docs/reader-xteink/benchmarks.md`, a new `dev/emu-steps/readerhub-sync-in-book.txt`. The firmware patch
used to measure is **not committed**: `mustStop()` ignores `Screen::Reading`, and the second page turn calls
`worker::request(SyncTrigger::Manual)`.

- [x] **Step 1:** eink-qemu, HTTPS test build (`mise run build-tls`, `dev/tlstest.go`), the card of
  `readerhub-layout-radio` plus one reader-hub book. Three runs each of: sync with the page laid out and nothing else;
  page turns during it; a jump to a large chapter not laid out yet during it. The radio stays on until the end (known
  eink-qemu defect).
- [x] **Step 2:** record internal low point, largest block, and any failed layout or sync, in a new section of
  `benchmarks.md`, next to the 75.6 KB already known (book opened during an HTTPS sync).
- [x] **Step 3: verdict.** Fits when no run fails and the low point stays above 40 KB with a largest block above 16 KB
  (`BACKGROUND_BUILD_MIN_MAX_ALLOC`). Otherwise stop: the main session reports to Gabriel before anything is built.
  Result: the low point is under 40 KB of DRAM, nothing failed; Gabriel chose the background sync (2026-12-28).
- [x] **Step 4:** commit the figures and the steps file.

Bluetooth cannot be measured in eink-qemu, and Gabriel has no remote (2026-12-28). A sync asked while one is connected
is allowed and not verified (design, "Memory" and "Later").

## Task 2: the client's rules

**Files:** `lib/ReaderHub/ReaderHubClient.{h,cpp}`, tests in `test/reader_hub/ReaderHubClientTest.cpp`;
`src/readerhub/ReaderHooks.cpp` only to keep building.

**Produces:**

```cpp
// A newer position another device wrote for the open (protected) book, to propose. Never saved.
struct Candidate {
  std::string doc;
  Position position;
  int64_t rev = 0;
};
struct PendingJump {
  Jump jump;
  int64_t rev = 0;
};

// ReaderHubClient, next to `held` (not persisted). Reset by every request built and every adopted reply, then set
// for a protected document.
std::optional<Candidate> candidate;

// Replaces takeJump(): same rules, but changes nothing. The caller then calls positionLanded().
std::optional<PendingJump> jumpToApply(const std::string& doc, const std::string& version, int spineCount,
                                       CountVisible countVisible, void* countCtx) const;
// Replaces positionApplied(). The page of the position at `rev` is shown and saved: it becomes the write base and
// localPosition, queued positions of `doc` go, toApply and the candidate too. False, nothing changed, when neither
// toApply nor a still valid candidate has that revision.
bool positionLanded(const std::string& doc, int64_t rev);
// « Rester ici »: `rev` becomes the write base and `here` is queued on it, in place of any queued position. False,
// nothing changed, when the candidate is not at `rev` or no longer valid.
bool stayHere(const std::string& doc, int64_t rev, const Position& here);
```

A candidate is **valid** while `rev > docs[doc].positionRev` and `pendingCycleToken` is empty (a queued `MarkUnread`
always sets it).

Dropping a queued position sets `lastWriteId` back to the last write the server may have, else our own write comes back
as another device's.

`applyReply`, for a protected document that has a `DocState`:

- `status` is adopted when `s.cycle == d.cycle`, `pendingCycleToken` is empty and no status update is queued (issue 92);
- a candidate is set when also: `s.positionRev > d.positionRev`; `held[doc] == file == s.position.file`;
  `s.positionWriteId` is neither `d.lastWriteId`, nor in `sentIds`, nor the `prevWriteId` of a queued position. A
  queued position does not prevent it;
- everything else stays untouched, as today. One `LOG_INF` for a candidate: both positions and the revision.

- [x] **Step 1: tests, failing.** Reproducer of issue 92 first (`ProtectedNewBookKeepsReadingStatus`: position queued,
  sent, reply with the book protected and state "reading", `status()` is "reading"). Then, one test each:
  - `ProtectedStatus...`: not adopted in another cycle, nor with a `MarkRead` queued; position, revision and base
    unchanged when it is.
  - `Candidate...`: set for a foreign write; still set with a position queued; not set for another version in the
    manifest, another version in the position, a new cycle, a lower revision, revision 0, `lastWriteId`, a write in
    `sentIds` followed by another position queued during the sync; not set for a book that is not protected; never in
    `toApply`; gone after the next reply.
  - `positionLanded`: from `toApply` (the assertions of today's `positionApplied` tests); from the candidate with a
    position queued (queue empty for that document, `positionRev == rev`, `localPosition` the received one); a wrong
    revision, and a candidate whose base has moved past it: false, the client's persisted state unchanged.
  - `stayHere`: one position queued, `baseRev == rev`, also when `here` equals `localPosition` and when another was
    queued with the old base; a `MarkRead` queued stays; stale: false, unchanged.
  - `jumpToApply`: today's `takeJump` tests, with base and `toApply` unchanged after the call.
- [x] **Step 2:** run them; they fail to compile, and the issue 92 one fails on "unread" once the rest is stubbed.
- [x] **Step 3:** implement. In `stayHere`, remove the document's queued positions, set `positionRev`, reset
  `localPosition`, then `queueSetPosition()`.
- [x] **Step 4:** the `takeJump` hook keeps its behaviour for now: `jumpToApply()` then `positionLanded()` at once.
- [x] **Step 5:** host tests and x4pro build pass; commit.

## Task 3: a position is adopted once its page is saved

**Files:** `src/readerhub/ReaderHooks.{h,cpp}`, `src/activities/reader/EpubReaderActivity.{h,cpp}`.

**Produces:**

```cpp
// Hook, replaces takeJump(): changes nothing; the reader calls positionLanded() once the page is shown and saved.
std::optional<PendingJump> jumpToApply(const std::shared_ptr<Epub>& epub);
void positionLanded(const std::shared_ptr<Epub>& epub, int64_t rev);  // adopts and saves the state, one log line
// EpubReaderActivity
struct PendingLanding { int spine; uint32_t offset; int64_t rev; };
std::optional<PendingLanding> pendingLanding;
void jumpToPosition(const readerhub::PendingJump& to);  // under the render lock, or from loadBook()
```

- [x] **Step 1: reproducer.** On the simulator, with the SD of `readerhub-position` and a newer position from another
  device (as `readerhub-position-in`), a temporary `abort()` at the start of `renderBook()`: after the crash,
  `state.bin` has the new base while `progress.bin` has the old page. Not committed; give its output in the report.
- [x] **Step 2:** `jumpToPosition()` takes what `loadBook()` does today (`clearDeferredReposition()`, spine, page 0,
  `pendingOffsetJump`, `fallbackSpineIndex = -1`) and also resets `section`, `pendingPageJump`, `pendingAnchor`,
  `pendingPercentJump` and `bookFinished`, then sets `pendingLanding`. `loadBook()` calls it.
- [x] **Step 3:** in `renderBook()`, right after the progress save: when that page is saved (just now, or already),
  `pendingLanding` is cleared, and `positionLanded()` called if that page is the one at its offset, in its spine.
  A failed save or layout leaves it for the next render; any other saved page drops it. A partial cache that stops before
  the offset is laid out up to it.
- [x] **Step 4:** the crash of step 1 now leaves the old base, and the next opening lands on the received page.
  `readerhub-position-in` passes unchanged; closing right after it queues nothing.
- [x] **Step 5:** host tests, x4pro build; commit.

## Task 4: a sync pass for the open book

**Files:** `src/readerhub/SyncWorker.{h,cpp}`, `lib/ReaderHub/Screens.cpp`, `test/reader_hub/ScreensTest.cpp`,
`src/activities/reader/ReaderActivity.cpp` (one call in `onEnter()`, before `loadBook()`).

**Produces:**

```cpp
namespace readerhub::worker {
// Every reader, at opening, any format. Another path than the last one is another book.
void noteBookOpened(const std::string& path);
// A manual pass for the book last opened: protected until the pass ends, nothing downloaded, and the reader does not
// stop it. Same merging as request(): a pass running gets one more after it.
void requestForBook();
}
```

- [x] **Step 1: test, failing.** `classifyScreen`: `ClipSelection`, `DictionaryDefinition`, `DictionaryWordSelect`,
  `FootnotePopup`, `TextSettings`, `QrDisplay`, `LinkQr` and `PositionQuestion` are `Reading`. `Busy` and `Reading`
  stop an ordinary sync alike, so nothing changes for those; check the effect on `WifiPolicy::tick` (idle switch-off)
  and say it in the report.
- [x] **Step 2:** `noteBookOpened()` keeps the path (under a `HubLock`) and increments an atomic book number when it
  changes. A pass carries the number it was asked for, 0 for an ordinary one. `mustStop()`: on `Reading`, stop unless
  the pass's number is not 0 and is still the current one; the other screens as today. The number goes with
  `nextTrigger` under `passLock` (integers only there): the last request's number wins, Manual still wins over Auto.
- [x] **Step 3:** `runPass()` for a book: `protectedDocs` is that document, `downloads = false`, `detail = "book open,
  no downloads"`. `requestForBook()` publishes `Screen::Reading`, as `request()` publishes `SyncFriendly`.
- [x] **Step 4:** the opening of a book must not clear a candidate of the pass still running for it, but must clear one
  left from before: `noteBookOpened()` resets `client.candidate` when no pass runs or the path changed, and each pass
  resets it as it starts.
- [x] **Step 5:** host tests, x4pro build, `readerhub-open-during-sync` still stops the ordinary sync; commit.

## Task 5: the menu entry, the notice and the question

**Files:** `src/readerhub/ReaderHooks.{h,cpp}`; new `src/readerhub/SyncText.{h,cpp}` and
`src/readerhub/PositionQuestionActivity.{h,cpp}`; `src/readerhub/ReaderHubActivity.cpp` (uses `SyncText`);
`EpubReaderMenuActivity.{h,cpp}`, `EpubReaderActivity.{h,cpp}`, `ActivityResult`; both translations.

**Produces:**

```cpp
// SyncText: the status line's words, moved out of ReaderHubActivity::updateStatusLine(), which now calls them.
std::string outcomeText(SyncOutcome outcome, bool paused, unsigned queued);  // "" for Ok
std::string syncedAtText(int64_t at);  // "Synchronisé à 19 h 03"; "Synchronisé" for a clock never set

// Hooks
// Queues the page shown, with readerClosing()'s rules (shared code) but never mark_read, then requestForBook().
void syncFromBook(const std::shared_ptr<Epub>&, const Section*, const CrossPointPosition&);
std::string bookSyncResult();  // STR_RH_NOT_CONFIGURED, STR_RH_STATE_UNREADABLE, else the two above
struct Received { PendingJump to; double fraction; };
// The candidate for this file. One that cannot be mapped is forgotten, with an error line.
std::optional<Received> receivedPosition(const std::shared_ptr<Epub>&);
void stayHere(const std::shared_ptr<Epub>&, const CrossPointPosition& here, int64_t rev);
void forgetReceived();
```

- Menu: `MenuAction::HUB_SYNC`, shown for a reader-hub book, right after the chapters entry (so first in the toolbar's
  "More" panel); `MAX_MENU_ITEMS` becomes 20. Label `STR_RH_SYNC_BOOK`: "Synchroniser avec reader-hub", "Sync with
  reader-hub". It stays apart from « Synchro progression » (KOReader). Not offered with no page shown (end screen, empty
  chapter): closing the book from the end screen already queues the end and the read mark.
- Question: `STR_RH_NEWER_POSITION` "Position plus récente trouvée"; `STR_RH_HERE` "Ici : %s", `STR_RH_RECEIVED`
  "Reçue : %s"; `STR_RH_STAY` "Rester ici", `STR_RH_GO` "Y aller". English: "Newer position found", "Here: %s",
  "Received: %s", "Stay here", "Go there".
- Each place reads "<chapter>, page 12/40 (31 %)". The chapter's title is cut to one line of the dialog, left out when
  unknown. The received page is given only when that chapter's section file loads complete for the current layout
  (`Section::loadSectionFile`, no build). "Here" uses the status bar's percentage; "Received",
  `epub->calculateProgress(spine, fraction)`.
- `PositionQuestionActivity` (name `PositionQuestion`) draws an `OptionPopup` over the page: the title, "Ici" as its
  headline, "Reçue" as its message, the two buttons one above the other (the component's layout), « Rester ici »
  selected first. Its result: `Stay`, `Go`, or cancelled (tap outside, Back).
  Only input started once it is fully on screen answers it.

- [x] **Step 1:** `SyncText`, with no change on the reader-hub screen (`readerhub-pause`, `readerhub-wifi-off` pass).
- [x] **Step 2:** the entry in both menu styles, and `syncFromBook()`; the notice `STR_RH_SYNCING`, then the result,
  each for `BOOKMARK_MESSAGE_DURATION_MS`, drawn where `renderBook()` draws the other messages.
- [x] **Step 3:** in the reader's `loop()`, after the overlay's handling (so never behind a menu or a dictionary) and
  only with a page shown (`section` set, not the end screen): once the pass asked here has ended
  (`!worker::running()`), ask `receivedPosition()`.
  - None: the result notice.
  - On the page shown (same spine, and `getPageForVisibleTextOffset(offset)` is the current page): `positionLanded()`,
    then the result notice.
  - Otherwise the question, in place of the notice. `Go`: `jumpToPosition()`. `Stay`: `stayHere()`. Cancelled:
    `forgetReceived()`. One log line per answer, with the revision.
- [x] **Step 4:** x4pro build, host tests; look at the question's screenshots in portrait and landscape, with a long
  chapter title and without a title; commit.

## Task 6: end-to-end scenarios

**Files:** `dev/scenarios/readerhub-book-*.txt`, `dev/e2e_readerhub.py`, `docs/reader-xteink/AGENTS.md`.

Each starts from a copy of `readerhub-e2e`'s SD; "another device" writes through the device API, as `list_progress`
does. The server is checked after each.

- [x] `readerhub-book-sync`: turn a page, sync from the menu: the server has the page, the book is still open, nothing
  downloaded (one held EPUB removed beforehand), `sync.log` has "sync manual (book open, no downloads)". Both menu
  styles.
- [x] `readerhub-book-go`: a position in another chapter: the question, « Y aller », the page is there; closing queues
  nothing; the next page turned is sent on the new base.
- [x] `readerhub-book-stay`: a position further on: « Rester ici », sync again: the server ends on the page here.
- [x] `readerhub-book-dismiss`: tap outside: page and server unchanged; a second sync asks again.
- [x] `readerhub-book-turns`, through `dev/slow_proxy.py <url> sync`: pages turn, the menu opens and closes during the
  sync, no question about the page sent; then the same with the book closed during it (the sync ends), and with another
  book opened (it stops).
- [x] A question left unanswered: the book closed during its sync, the reader-hub screen's own sync started, the book
  reopened during that one: no question from the first sync.
- [x] A finger held while the question opens: its release answers nothing, a new tap does. The end screen's menu has no
  sync entry.
- [x] Status (issue 92): a book never started, read, put to sleep open: "En cours" in the list out of network.
- [x] The whole `mise run e2e-readerhub` and `mise run emu-readerhub` pass; `AGENTS.md` describes the entry, the
  question, the new scenarios and the adoption order; commit.

## Task 7: before the merge

- [x] Task 1's emulator runs again on the final build, without the temporary patch; figures updated.
- [x] Final review of the whole branch, CI green.
- [x] On the X4 Pro, with Gabriel's agreement for the flash (2026-12-28, d1414e46, all four ok): both answers, page turns during the sync; a tap
  while the question is being drawn, which must not answer it; the `[RHUB]` heap
  lines of a sync with the book open (`benchmarks.md`); the frontlight panel opened during it. Not measured: the render
  task's stack. The notices over the text get in the way of reading: a bottom banner, issue #96, in a later PR.
- [x] The PR closes #92.

## Later

- An answer given while one more sync is already running can be followed by a second question.
- An ordinary sync still pending when a book is reopened can start behind that book's rename keyboard, the book not
  protected: its file could be replaced while open. Very rare.
- With Power or Home set to « Confirm » (not the default), a press made while the question is drawn can answer « Stay
  here »: the double-click delay releases it afterwards.
- Asking the question deletes the received chapter's cached layout when it was made with other layout settings.
