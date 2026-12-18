# Merge upstream/develop (2026-12-18) into main

- [x] Merge `upstream/develop` (326ab3e6, 19 commits) on `chore/merge-upstream-2026-12-18` (2026-12-18, ab752976)
- [x] `mise run build` passes (2026-12-18, after renaming `needsWakeRefresh` to upstream's `cleanInitialHome` in `main.cpp`'s reader-hub wake call, folded into the merge commit 445cc939)
- [x] Draft PR against `main`: https://github.com/Crocmagnon/reader-xteink/pull/58 (label `à tester`), `smoke-emu` PASS on 445cc939
- [x] Review of 445cc939 (Opus): firmware merge clean; found the simulator build broken (upstream's 5-arg
  `displayWindow`), fixed in 4d26f8a5; `sim-build`, `smoke-sim`, `e2e-readerhub` PASS on 4d26f8a5
- [x] Re-review of 445cc939..4d26f8a5 (Opus): fusionnable, no defect (2026-12-18)
- [ ] CI green
- [x] Flashed on the X4 Pro (2026-12-18, 7daf4471, backup `dev/out/device/flash-20261218-215427.bin` in the
  worktree): boots to Home, version line OK
- [x] Gabriel's test on the X4 Pro: the 3 checks OK (2026-12-18); PR marked ready, label removed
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
- Reader-hub list: a book closed on its last page is now saved as end of book (upstream), so its row reads
  "Reading 100%" while the hub has not marked it read (mark_read still only from the end screen). Reviewer: cosmetic.
- `epubProgressAt` could use `BookMetadataCache::readProgressSizes` like upstream and cap at 99 (list percentage
  for a remote position can read 100% on the last page while Home reads 99%).
- `readerClosing` gets `atEnd = isAtEndOfBook()`: a finished book now reopens on its last page, not the end screen,
  so closing it there queues no `mark_read` (already read); check on the device it does not flip back to "reading".

Branch `chore/merge-upstream-2026-12-18`, worktree `../reader-xteink-upstream-merge`.

## En cours

- CI on PR #58: clang-format, cppcheck, unit tests pass; the 10 builds wait for a runner. `gh pr checks 58 --watch`
  in background; on green, `gh pr ready 58`; on red, read the failing job's log.
- Sim builds: use `-j 4` (`mise run pio -- run -e simulator_x4pro -j 4`); the default parallelism hits the 4G cap.
- Told the session "Module Crosspoint plutôt qu'un fork" (PR #57, waits for this merge on main) to expect a
  message once the merge is on main: send it then.

## Pour l'utilisateur, non lu

- Waiting for Gabriel's explicit order to fast-forward `main` to the PR head (merge 445cc939 + simulator fix
  4d26f8a5 + state.md commits; CI green on 4d26f8a5). The backup lives in the worktree's `dev/out/device/`: copy
  it out before removing the worktree.
- Answered: what automated tests back an upstream merge (CI unit tests and builds, simulator and emulator
  smoke, reader-hub and OTA e2e; not covered: real display, touch, device memory).
