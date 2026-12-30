# Keep following upstream with a slimmer fork rather than a hard fork or a rewrite

Date: 2026-12-30 · Status: accepted

## Context

The firmware carries features that Gabriel does not use on the X4 Pro, some of which hold internal RAM while
idle. The question was whether to keep following CrossPoint, fork it for good, or rewrite the firmware.

Following upstream still pays off and still costs little: 4 upstream merges in December 2026, 105 commits, about 40
of them improving reading, the display or the X4 Pro, with 0, 1, 2 and 10 conflicting files per merge.

## Decision

Gabriel (2026-12-30): keep following upstream with a slimmer fork. Unused features are cut at build time where a
switch exists, otherwise hidden from the menus, never deleted.

The first cut is in `platformio.ini`: the X4 Pro envs leave out the Bluetooth page turner, the Dessen apps and every
interface language but French and English. A build without the radio also needs one guard in the code:
`bleturner::begin()` (`lib/BlePageTurner/src/Runtime.cpp`) does nothing there, so settings saved with Bluetooth on
act as off and are left alone. Without it the refused radio start kept the reader's background chapter build parked.

## Rejected options

- **C++ hard fork**, deleting what is unused: about 33,000 lines could go, but it would gain barely more RAM or speed
  than the slim fork, and upstream's improvements would be lost or ported by hand.
- **Rust rewrite**, not now: almost everything would have to be rewritten (drivers, EPUB layout, fonts, hyphenation,
  dictionary, USB), `esp-radio` 1.0 is still a release candidate, only about 1,500 lines could be shared with
  reader-kobo, and the build speed was not measured.

## Consequences

- The diff with upstream stays small, and the code and tests of the features left out stay in the tree: removing
  `reader_xteink_slim` from an env's `extends` in `platformio.ini` brings them back.
- Upstream merges, their conflicts and the code we do not use stay.
- Reopen the question when an upstream merge costs more than one day, or when upstream goes in a contrary direction.
  Reopen the Rust option when `esp-radio` 1.0 is stable and a Rust reader for the X4 Pro is usable daily.
