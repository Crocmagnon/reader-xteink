# reader-hub: mark an in-progress document unread (2026-12-11)

Card `liseuses-x4pro-marquer-non-lu`. Short design, approved by Gabriel on 2026-12-11 (board point
`x4pro-suite-non-lu-conception`).

## Intent

On the X4 Pro, a document can only go back to unread when it is read. Gabriel wants to put any started document
back to unread ("new"), as on Plato (reader-kobo), and have it stay so.

## Current state

- `ReaderHubActivity::onRowLongPress` offers Open plus Mark as read, or Mark as unread only when the row is read.
- `ReaderHubClient::queueMarkUnread` already does what reader-kobo's `record_local` does: a `mark_unread` with a new
  cycle token, the local position dropped, any pending server position dropped. The server restarts the position
  (`reading.Reconcile`: `position = {file}`, `cycle++`). Nothing to change in the sync.
- CrossPoint keeps its own reading position per book file (`<epub cache>/progress.bin`). After a local mark unread,
  reopening the book resumes at that page; closing it then queues a `set_position` from there (`readerClosing`:
  no local position any more, and not at the start), and the document is "reading" again. A read book marked
  unread reopens on its end screen and is marked read again on closing.
- A mark unread made on another device already works: the server's start position is pending for this file, and
  `takeJump` jumps to it at the next opening.

## Design

1. Long-press options: reading: Open, Mark as read, Mark as unread. Read: Open, Mark as unread. Unread: unchanged
   (Open, Mark as read).
2. Mark as unread also removes the book's `progress.bin`, so it reopens where a first opening lands (the text
   reference) and the Home screen's progress for it goes too.
3. Label: the existing "Mark as unread" / « Marquer comme non lu », matching the list's « Non lu » status.

## Approaches

- Remove `progress.bin` (chosen): the book reopens exactly as never opened; one file removal on the UI thread.
- Queue a start position to apply (`toApply` at spine 0): reuses the incoming path, but opens on spine 0 (the
  cover) rather than the text reference, keeps the Home screen's old percentage, and invents a server revision.
- Clear the whole book cache (`Epub::clearCache`): also drops the layout caches, rebuilt slowly on the next opening.

## Non-goals

Mark as read keeps the reading position. No change to the sync protocol or to the incoming direction.

## Verification

A simulator scenario first, red on `main`: mark the in-progress "Three Stories" unread, reopen it, close it; it
must stay unread (no `set_position` queued, the book opened at the text reference). Then on the X4 Pro.
