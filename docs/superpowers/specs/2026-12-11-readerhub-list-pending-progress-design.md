# reader-hub: the list shows the progress learnt from another device (2026-12-11)

Card `liseuses-x4pro-progression-liste`. Short design, approved by Gabriel on 2026-12-11 (board point
`x4pro-suite-carte4-conception`).

## Intent

Seen at the 2026-12-09 trial: a book was read further on the Kobo (69 %), the X4 Pro synced and adopted that
position, but its list kept showing the old "En cours N %" until the book was reopened.

## Current state

- A position written elsewhere waits in `ReaderHubClient::toApply` (`positionToApply(doc)`) until the next opening,
  where `takeJump` moves the reader there and it becomes the write base.
- The list row of a "reading" document shows `loadBookProgress` (`src/util/BookProgress.cpp`): the percentage of
  this device's `progress.bin`, so the old position until the book is reopened.

## Design

When a position from another device waits for the held file version (`position.file == held`), the row shows that
position's percentage, computed as CrossPoint computes its own: `Epub::calculateProgress(spine, fraction)`. The
reader-hub fraction is within the spine item, as CrossPoint's. Otherwise the row is unchanged.

- `epubProgressAt(path, spine, fraction)` in `src/util/BookProgress.cpp`, beside `loadBookProgress`; both share the
  metadata load and the rounding.
- A position whose spine is out of range, or a book with no metadata cache yet, falls back to `loadBookProgress`:
  with such a spine `takeJump` leaves the position pending and the reader opens at the local one.
- No marker, no extra memory: the row already loads the book's metadata for `loadBookProgress`, once per row.

## Approaches

- The percentage of the pending position (chosen).
- A "newer position elsewhere" marker without a percentage: less useful, and a new string and icon.
- Writing `progress.bin` at sync time: needs the chapter laid out into pages, far too heavy during a sync.

## Limits

- A document never opened on this device has no metadata cache (`book.bin`) and none is built for the list: its row
  shows "En cours" without a percentage, as before.
- `takeJump` also leaves the position pending when the chapter's visible text cannot be counted (an unreadable
  chapter, `countVisibleText`). The row then shows the other device's percentage while the book opens at the local
  position. Counting the text of each row's chapter to detect that is too costly for a corrupt-chapter case.

## Verification

`readerhub-list-progress` in `mise run e2e-readerhub`: after part 1 (local progress 33 %), another device writes
spine 2, fraction 0.5 on the server; after a sync the list must show 84 %. Red before the change (33 %), green with
it. Then on the X4 Pro.
