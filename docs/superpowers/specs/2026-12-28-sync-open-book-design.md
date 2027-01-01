# Sync with a book open

Date: 2026-12-28 · Issue: https://github.com/Crocmagnon/reader-xteink/issues/86 · Status: accepted
(Gabriel, 2026-12-28; the sync at wake added the same day, once the sleep sync was merged)

Same feature as reader-kobo's [issue 125](https://github.com/Crocmagnon/reader-kobo/issues/125), whose
[design](https://github.com/Crocmagnon/reader-kobo/blob/main/docs/plans/2026-12-28-sync-livre-ouvert-design.md)
is the reference for the rules on positions. "Designer's call" marks a choice
made while writing, accepted with the design.

## Intent

Go from one reader to the other without closing the book. Before PR 1, a position was queued when the book closed or
the device slept, and it left with the next sync, which a sleep often did not start.

## Goals

- Sleep sends the page just read, without keeping the device awake more than 20 s for it.
- A manual sync from inside a book sends the current page, while reading goes on.
- Waking in a book catches up with what was read elsewhere meanwhile, without a gesture.
- A position received from another device is shown (chapter, page, percentage) and applied only if the reader agrees.

## Non-goals

- An automatic sync while reading, other than the one a wake or the book's opening starts.
- A sync at a wake on Home or on the reader-hub screen.
- A change to the server or its rules, or to the KOReader sync of the reader menu.
- XTC books: reader-hub only sends EPUBs.

## Anti-goals

- Moving the page being read without asking.
- Losing a position, or overwriting a newer one unasked.
- Wi-Fi switched on at every sleep or wake far from any known network.

## Before PR 1

- `syncOnSleep` (`src/readerhub/ReaderHooks.cpp`) runs after the sleep screen is drawn and the reader closed, so the
  position is queued by then. It syncs only when `sleepSyncDue` says so: last sync an hour old, or files left to
  download (with a 10 min retry rule). A queued position does not count. Ceiling 60 s, any key stops it.
- A background sync stops as soon as a book is in front (`mustStop`, `src/readerhub/SyncWorker.cpp`).
- `applyReply` skips a protected document (the book open at sleep) entirely: a position received for it is dropped,
  and comes back with the next sync.
- `takeJump` applies a received position at opening, without asking.
- The server takes a write as current when its base revision is the current one, or when the last write is this
  device's own. So going back a few pages between two sleeps is not lost, as long as no other device wrote.

## Approaches

1. **Extend the existing sync** (chosen, as on the Kobo): one mechanism touches the queue and the positions.
2. A separate exchange for the open book: two mechanisms on the same queue, with a risk of losing a position.
3. Close, sync and reopen the book: little code, but it blocks reading and applies the position without asking.

Order: the sleep sync first, the reverse of the Kobo's. It is the smaller part, and useful alone. The sync at wake comes
last, in its own PR: it only adds a trigger to PR 2's sync and question, which can be tried by hand before they show at
each wake (Gabriel, 2026-12-28).

## PR 1: the sleep sync sends the position (merged, #88)

- An update waiting in the queue (position, read or unread mark) or a link to save makes the sleep sync due, wherever the device sleeps
  from. *(Designer's call: also from Home, where Back leaves a position queued with no sync.)*
- Due only for that reason, the sync is **short**: request and reply, no download, 20 s at most, Wi-Fi join included.
- Due for one of today's reasons, it stays as today: downloads, 60 s. *(Designer's call: otherwise no file would
  download during sleep any more.)*
- A sync without downloads that leaves files missing does not count as the last sync, so today's rules for files are
  unchanged: `lastSyncTime` and `outcome` keep the values of the last full one. The attempt itself is recorded:
  `lastAttemptTime` is now and `lastAttemptOutcome` "ok", so an older failure leaves the status line; but a "stopped"
  already there stays, because it says that downloads were cut short and are due at once. With nothing missing, it
  counts as a full one.
- Unchanged: the sleep screen comes first (a background sync still running is waited for before it, up to 15 s; if it
  does not end in time, the sleep sync is skipped and the position stays queued), any key stops the sync and wakes the
  device, none runs below 20 % of battery, in the "off" Wi-Fi position without a connection, or during the pause.
- No network found, or the 20 s spent while still joining: automatic syncs pause, so the next sleep or wake does not try
  again. As today, a manual sync, a join that succeeds (at boot in the "always" position), a connection made on another
  screen, a change of Wi-Fi position or a power loss lifts the pause. The 20 s spent waiting for the server: no pause,
  the position stays queued.

20 s comes from the Kobos' logs (7 to 8 s usually). It is a constant, to check against `sync.log` on the X4 Pro.

## PR 2: manual sync and the question

### Starting it

For a reader-hub book, the reader menu, in both its styles, has a « Synchroniser » entry. Its label must stay distinct
from KOReader's « sync progress » entry when both show. A tap:

1. queues the current page, with the rules of closing the book (nothing queued if the page has not changed), but never
   marks the book read;
2. starts a manual sync: it may join in every Wi-Fi position and lifts the pause;
3. shows a short notice, « Synchronisation… », then the result in the words of the reader-hub screen's status line.
   The question replaces that second notice. A success gives the time of this very sync, even when files are missing
   and it does not count as the last one.

This sync downloads nothing: the files come with the sync that already starts on returning to the reader-hub screen.
*(Designer's call, differs from the Kobo: page turns do not compete with a download for the SD card and memory.)*

It goes on while pages turn, in the book's own screens (menu, contents, dictionary, footnotes) and after the book is
closed. It stops when another book opens, on a screen that needs the network, for the USB drive and at sleep. What was
not sent stays queued, and makes the sleep sync due.

### The question

```
┌──────────────────────────────────────┐
│  Position plus récente trouvée       │
│                                      │
│  Ici :    ch. 4, page 12/40 (31 %)   │
│  Reçue :  ch. 6, page 3/28 (47 %)    │
│                                      │
│   [ Rester ici ]     [ Y aller ]     │
└──────────────────────────────────────┘
```

"ch. 4" stands for the chapter's title, shortened if needed, left out if unknown. CrossPoint numbers pages per
chapter and only knows them once the chapter is laid out: a received page not known yet is left out, and the chapter
and percentage remain. *(Designer's call: no chapter is laid out just for the question.)*

- **Y aller**: the book goes to the received position, which becomes the write base. A position still queued for the
  book is dropped.
- **Rester ici**: the received revision becomes the write base and the current page is queued on it, replacing any
  position still queued. The next sync sends it and the server accepts it, even if it is less advanced.
- **Tap outside, or Back**: nothing is decided, the received position is forgotten. The next sync brings it back: with
  the book open (manual, or at wake), the question returns.
- **Closing the book without answering**: as today. If pages were turned, the server keeps the furthest of the two;
  otherwise the next sync with the book closed receives the position again, and it applies at the next opening.

### When it shows

- After a manual sync from the book, and after the sync at wake (PR 3) or at the book's opening. A position already
  received when a book opens from a list is still applied without asking.
- Not for a position received by the sleep sync: it is dropped, as today, and the sync at wake asks for it again.
- Only with the page on screen: behind a menu or the dictionary, it waits.
- Not when the received position falls on the page shown: it is adopted silently.
- Not for another version of the file than the open one, nor after a mark unread made elsewhere (a new reading cycle):
  the next sync with the book closed handles these, as today.

### How it fits

- `applyReply` still leaves the open document's position, revision and base untouched. It adopts its status when the
  cycle is the same and no read or unread mark is queued for it: otherwise a new book shows as unread until the next
  sync ([issue 92](https://github.com/Crocmagnon/reader-xteink/issues/92)).
- It also reports a **candidate**: a position with a revision higher than the adopted one, not written by this device,
  in the same reading cycle, when both the manifest and the position name the file version that is open. A lower
  revision (server restored from a backup) gives no candidate: in the same cycle the page read here is sent back at once
  (reader-hub's spec), in an earlier one it is left to the next sync with the book closed. "Written by this device"
  means the last write queued or any write sent in this sync: a page turned and queued during the sync must not make the
  page sent just before look like another device's.
- The candidate is **not** put in `toApply`, which the next opening applies without asking: it stays in memory. So a
  crash, a restart, a sleep or a KOReader sync before the answer never moves the page: the position is forgotten, and
  the next sync brings it back. The state file's format does not change.
- The answer is a pure operation of `ReaderHubClient`, tested on the host. It carries the revision shown, and does
  nothing if the state has moved on since.
- « Y aller » moves first and records after: the state takes the new write base only once the received page is shown and
  written to `progress.bin` (its page number needs the chapter laid out). A crash in between leaves the old base, so the
  old page can never be sent as an update of the position it did not follow.
- The book open when the sync starts stays protected until the sync ends, even if it closes meanwhile.
- `HubLock` is never held while laying out a page, and the render lock is never taken under it.

### A crash while a book opens

`takeJump` has the same crash window today, when a book opens: it saves the new write base before the page is laid out
and `progress.bin` written. A crash there reopens the old page, which can then overwrite the newer one. PR 2 fixes it,
with the order used for « Y aller » (Gabriel, 2026-12-28).

### Memory

Internal RAM low points measured in the emulator, HTTPS, the book already open (`docs/reader-xteink/benchmarks.md`,
"A sync behind an open book"; DRAM only, without the RTC heap that the firmware's `[MEM]` line also counts):

- worst case known at the time of the choice, a 53 KB chapter laid out during the TLS handshake: 37.8 to 38.2 KB of DRAM, of which 5.8 to 6.2 KB in
  the main heap, the rest being a 32 KB region that stayed untouched;
- the same chapter laid out while the reply is awaited: 54.1 KB (main heap 22.0 KB);
- page turns during the sync, or the sync alone: 63.1 KB (main heap 31.1 KB).

Nothing failed. The worst case is under the 40 KB the plan had set. Gabriel chose the background sync on 2026-12-28
with these figures, before a heavier chapter was measured (216 KB, 8 images). That one goes down to 24.0 KB of DRAM,
with the main heap nearly empty and the 32 KB region in use; nothing failed either. A Bluetooth page turner takes about 50 KB more: with one
connected the sync may fail for lack of memory (not measured, Gabriel has none). If the device shows that the sync or
a chapter layout fails for lack of memory, the fallback is a sync that blocks reading behind a notice, which the issue
accepts; Gabriel is told before it is built. On the final build (90d74e61, no patch) the worst case is 19.6 KB of DRAM,
main heap 0.2 KB, with the heavier chapter (32.8 KB and 1.1 KB with the 53 KB one), and nothing failed.

## PR 3: the sync at wake

As on the Kobo. A wake from sleep that reopens a reader-hub book shows the page, then starts a sync in the background:
PR 2's, positions and statuses, no download, and it goes on while pages turn. Reading never waits for it. A newer
position received brings up PR 2's question, some seconds after the page.

- It is an automatic sync: in the "off" Wi-Fi position without a connection, or during the pause, nothing is started
  nor recorded, as at sleep. 20 s at most, Wi-Fi join included. In the "always" position it follows
  the join made at boot, which has its own time limits. No network found, or the 20 s spent while still joining:
  automatic syncs pause, as at sleep. The 20 s spent waiting for the server: no pause.
- None below 20 % of battery, as at sleep. *(Designer's call.)*
- It also sends what is queued: a sleep sync cut short is made up for.
- It starts only after the first page is shown, and only for a wake from sleep: not after a restart, a flash or a
  crash, nor when the wake lands on Home or on the reader-hub screen.
- Opening a reader-hub book starts the same sync, under the same conditions (2026-12-31,
  [issue 144](https://github.com/Crocmagnon/reader-xteink/issues/144)): a wake on a list followed by an opening would
  else never ask. None when the last sync succeeded a minute ago or less, unless one was running as the book opened:
  the list's sync stops for the book, for memory, and the book's own follows. Downloads it left resume with the next
  sync.
- Going back to sleep meanwhile stops it as any background sync, then the sleep sync follows its own rules.
- If its join switched the radio on, the radio goes off as soon as it ends, rather than after the idle delay of 3
  minutes (Gabriel, 2026-12-28). It stays on in the "always" position, when another sync was asked meanwhile, and when
  a screen that may use the network is in front (the KOReader sync for instance): the radio is then that screen's. Every
  screen counts as one that may, except those known never to (the file browser, the image viewer, some settings
  screens): they stop the sync and the radio still goes off.
- Its start and its result show in a band at the bottom of the page, as for PR 2's sync
  ([sync banner](2026-12-29-sync-banner-design.md), which replaces this design's first rule, no notice at wake).
- `sync.log` names it (`sync wake`), with its outcome and duration as for the others.

It depends on PR 2's sync running in the background. If PR 2 has to fall back on a sync that blocks reading (Memory
above), PR 3 is not built without a new decision by Gabriel.

Accepted by Gabriel (2026-12-28): Wi-Fi goes on at each wake in a reader-hub book, and the question can come once
reading has started again.

Rejected: keeping the position received by the sleep sync in a file, to ask right at wake. The sync at wake brings it
back, with less code and no second path to the question. The cost: no question at a wake out of Wi-Fi range, or
during the pause.

## Accepted case: a position lost after a cut sync

1. The device sleeps on page 50 and the sync is cut before the request reaches the server.
2. Another device reads up to page 45 and syncs.
3. Back on the first one, the reader goes back to page 40 and syncs: the server ends at 40, and 45 is lost.

The device cannot tell a lost request from a lost reply, and PR 1 keeps the update as sent in both cases, so that going
back after a lost reply is not ignored, which is far more common. Accepted by Gabriel (2026-12-28). Rejected: clearing
the sent marks when the connection itself failed.

## Accepted case: a followed link

After following a link to another chapter (endnotes for instance), the page sent is the one shown, not the one the link
was followed from. If another device had written a newer position meanwhile, endnotes at the end of the book are
"further" and replace it, with no question. This exists today when closing the book there; sleeping there will now send
it more often. Notes shown in the popup are not concerned.

Accepted by Gabriel (2026-12-28): it takes a sleep or a sync at that very place and a newer position written elsewhere.
Rejected: sending the page the link was followed from, because someone who follows a link and reads on would keep
sending the old page.

## Traces

- The log and `sync.log` tell a short sleep sync from a full one, and say why it was due.
- One log line when a position is received for the open book (both positions, revision), one for the answer.

## What shows it works

Host tests: when the sleep sync is due, short or full, and what a short one records with files missing; the candidate
(other version in the manifest or in the position, new cycle, lower revision or 0, own write, own write followed by
another one queued during the sync); both answers, with a position queued, and «
Rester ici » behind the received position; an answer to a revision already replaced.

Simulator with the local stack: sleep in a book minutes after a sync, and the server has the page; a position written
by another device, then each answer, checked on the server; page turns during a slow sync. At wake: the question
and each answer, nothing tried during the pause, a slow server, sleep during the sync, the radio off once
it ends but left on under a screen that uses it, the "always" position.

On the X4 Pro, before each merge:

- PR 1: read, sleep, and find the page on the Kobo. Out of Wi-Fi range, sleep twice: the second tries nothing.
- PR 2: both answers, page turns during the sync.
- PR 3: read on the Kobo, wake the X4 Pro in the same book and answer; turn pages during the sync; wake out of
  Wi-Fi range.

## Later

- Several known networks in range that all refuse the join can use up the 20 s and pause automatic syncs.
- A KOReader sync started from a reader-hub book does not queue the page for reader-hub (existing bug).
- Server unreachable with Wi-Fi in range: each sleep with something queued tries again, up to 20 s.
- Going back to the previous page after « Y aller » (the Kobo has a navigation history).
- Going back on one device and turning a page on the other before syncing: the furthest wins, unasked (server rule).
- A sync at intervals while reading, or at a wake on Home or on the reader-hub screen.
- After a sleep far from any network, the pause also stops the syncs at wake once back in range, until a manual sync or
  a connection (same on the Kobo).
- Back to sleep right after a wake: the sleep screen can wait up to 15 s for the sync at wake to stop. To look at when
  PR 3 is tried on the X4 Pro.
- A minimum delay between two syncs at wake, if `sync.log` shows that they cost too much battery.
- Each HTTPS sync waits up to 5 s for SNTP even when the clock is already reliable (random start delay,
  `CONFIG_LWIP_SNTP_MAXIMUM_STARTUP_DELAY=5000`): radio and budget spent at each wake. The likely cause, not proven, of
  the 16.3 s sync in the emulator.
- A Home key gesture for this sync.
- An automatic page turn may turn the page right after « Rester ici ».
- Never exercised: no memory when the question opens, and the menu entry on an empty chapter.
- A sync with a Bluetooth page turner connected: measure its memory, and stop the remote during the sync if needed.

## Left to the builder

- How the worker is told that a sync may run with a book open, and how a wake is told from an ordinary opening.
- The entry's exact label and place, and how the status line's text is shared with the reader.
- How the deadline during the join is reported as "no network".
