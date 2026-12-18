# Merge upstream/develop (2026-12-18) into main

- [x] Merge `upstream/develop` (326ab3e6, 19 commits) on `chore/merge-upstream-2026-12-18` (2026-12-18, ab752976)
- [x] `mise run build` passes (2026-12-18, after renaming `needsWakeRefresh` to upstream's `cleanInitialHome` in `main.cpp`'s reader-hub wake call, folded into the merge commit 445cc939)
- [x] Draft PR against `main`: https://github.com/Crocmagnon/reader-xteink/pull/58 (label `à tester`), `smoke-emu` PASS on 445cc939
- [ ] CI green
- [ ] Independent review (Opus, relecture skill)
- [ ] Gabriel's test on the X4 Pro (flash with his agreement)
- [ ] Land: `git push origin <merge>:main` fast-forward, only on Gabriel's explicit order (docs/reader-xteink/AGENTS.md, "Merging upstream")

**Next step**: CI on the draft PR, independent review, e2e-readerhub; then the device test when Gabriel plugs the X4 Pro back.

**Decisions**:
- Gabriel agreed (2026-12-18) to `mise run backup-flash` then `mise run flash` of this merge on the X4 Pro. He then
  had to unplug it: backup stopped (read only, nothing written), no flash done. Ask again before flashing later.
- `src/util/BookProgress.cpp`: upstream's `loadBookProgress` taken whole (cached sizes, no EPUB load; 100% only at
  the end); the fork keeps `epubProgressAt` (reader-hub pending position) on the old `calculateProgress` path.
- `EpubReaderActivity::loadBook`: both blocks kept, reader-hub `takeJump` first, then upstream's "a finished book
  reopens on its last page" (a jump's spine is always < count, so it is a no-op after a jump).

**Later**:
- `epubProgressAt` could use `BookMetadataCache::readProgressSizes` like upstream and cap at 99 (list percentage
  for a remote position can read 100% on the last page while Home reads 99%).
- `readerClosing` gets `atEnd = isAtEndOfBook()`: a finished book now reopens on its last page, not the end screen,
  so closing it there queues no `mark_read` (already read); check on the device it does not flip back to "reading".

Branch `chore/merge-upstream-2026-12-18`, worktree `../reader-xteink-upstream-merge`.

## En cours

- Opus reviewer subagent on 445cc939 (relecture skill). Fix what it finds in scope (separate commits). If
  `ListAgents` no longer lists it and it never reported, relaunch with the same brief (merge resolution only).
- `mise run e2e-readerhub` (log `dev/out/e2e-readerhub.log`, uses reader-hub's local stack). Relaunch the same.
- Told the session "Module Crosspoint plutôt qu'un fork" (PR #57, waits for this merge on main) to expect a
  message once the merge is on main: send it then.

## Pour l'utilisateur, non lu

- Device: unplugged before anything was written (backup stopped, no flash). When it is back, ask before
  backup + flash, then the 3 checks in PR #58's description.
- Answered: what automated tests back an upstream merge (CI unit tests and builds, simulator and emulator
  smoke, reader-hub and OTA e2e; not covered: real display, touch, device memory).
